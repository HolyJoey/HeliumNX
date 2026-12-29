// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "platform/nx/shared_screen.hpp"

#include <cstring>
#include <utility>

#include "core/log.hpp"

// libnx opens the launcher's screen before main(). Here it does that in
// openLauncherScreen() (see -Wl,--wrap in CMakeLists.txt).
extern "C" {
extern u64 __nx_vi_layer_id;
void __real___nx_win_init(void);
void __wrap___nx_win_init(void);
void __wrap___nx_win_init(void) {}

Result __real_viCreateLayer(const ViDisplay* display, ViLayer* layer);
Result __wrap_viCreateLayer(const ViDisplay* display, ViLayer* layer);
Result __wrap_viCreateLayer(const ViDisplay* display, ViLayer* layer) {
    Result rc = __real_viCreateLayer(display, layer);
    if (R_SUCCEEDED(rc)) return rc;
    // Refused because of the shared layer: one straight from the display service.
    LOG("screen: no layer from the system: 0x%x", rc);
    u64 id = 0;
    if (R_FAILED(viCreateManagedLayer(display, ViLayerFlags(0), appletGetAppletResourceUserId(), &id))) return rc;
    __nx_vi_layer_id = id;
    rc = __real_viCreateLayer(display, layer);
    if (R_FAILED(rc)) LOG("screen: none of our own either: 0x%x", rc);
    return rc;
}
}

namespace ltnx {
namespace {

// Commands of vi's ISystemDisplayService (8.0.0 and newer).
constexpr u32 kGetMemory = 8225, kOpenLayer = 8250, kCloseLayer = 8251, kConnect = 8252, kDisconnect = 8253, kAcquire = 8254, kPresent = 8255,
              kCancel = 8258;

struct PoolSlot {
    u64 offset, size;
    s32 width, height;
};
struct Pool {
    s32 count;
    PoolSlot slots[SharedScreen::kSlots];
};
static_assert(sizeof(Pool) == 0x188);

struct Acquired {
    NvMultiFence fence;
    s32 mine[4];
    u32 pad;
    s64 slot;
};
static_assert(sizeof(Acquired) == 0x40);

struct Presented {
    NvMultiFence fence;
    s32 crop[4];
    u32 transform;
    s32 swapInterval;
    u32 pad;
    u64 layer;
    s64 slot;
};
static_assert(sizeof(Presented) == 0x50);

constexpr u64 kSlotSize = 1280 * 768 * 4;  // 720 lines, rounded up to whole blocks

// What the system said before the launcher had a screen.
u64 earlyBuffer = 0, earlyLayer = 0;

}  // namespace

void openLauncherScreen(bool askShared) {
    if (askShared) {
        appletIsSystemBufferSharingEnabled();
        if (const Result rc = appletGetSystemSharedLayerHandle(&earlyBuffer, &earlyLayer); R_FAILED(rc)) LOG("shared screen: no place from the system: 0x%x", rc);
    }
    __real___nx_win_init();
}

// nvMapLoadRemote also asks what kind of picture the memory was made for. This
// memory may not say, and nothing here needs it.
Result loadSharedMemory(NvMap* map, u32 id) {
    std::memset(map, 0, sizeof *map);
    Result rc = nvioctlNvmap_FromId(nvMapGetFd(), id, &map->handle);
    if (R_FAILED(rc)) {
        LOG("shared screen: memory %u refused: 0x%x", id, rc);
        return rc;
    }
    map->has_init = true;
    map->id = id;
    u32 kind = 0;
    const Result size = nvioctlNvmap_Param(nvMapGetFd(), map->handle, NvMapParam_Size, &map->size);
    const Result what = nvioctlNvmap_Param(nvMapGetFd(), map->handle, NvMapParam_Kind, &kind);
    map->kind = R_SUCCEEDED(what) ? NvKind(kind) : NvKind_Pitch;
    if (R_FAILED(size)) {
        LOG("shared screen: size of memory %u: 0x%x", id, size);
        nvMapClose(map);
    }
    return size;
}

// The graphics library stops the program when it cannot use memory, so this
// tries the same with an address space of its own first.
bool SharedScreen::fits(u32 id, u64 size) const {
    NvMap map {};
    Result rc = loadSharedMemory(&map, id);
    if (R_FAILED(rc)) return false;
    NvAddressSpace space {};
    const bool room = map.size == size;
    if (!room) LOG("shared screen: %u bytes instead of %llu", map.size, static_cast<unsigned long long>(size));
    bool ok = room && R_SUCCEEDED(rc = nvAddressSpaceCreate(&space, 0x10000));
    if (ok) {
        for (const NvKind kind : {NvKind_Pitch, NvKind_Generic_16BX2, NvKind_C32_2CRA}) {
            iova_t at = 0;
            if (R_FAILED(rc = nvAddressSpaceMap(&space, map.handle, true, kind, &at))) {
                ok = false;
                break;
            }
            nvAddressSpaceUnmap(&space, at);
        }
        nvAddressSpaceClose(&space);
    }
    if (room && !ok) LOG("shared screen: the GPU cannot use it: 0x%x", rc);
    nvMapClose(&map);
    return ok;
}

bool SharedScreen::openLayer() {
    Service* vi = viGetSession_ISystemDisplayService();
    const struct {
        u64 handle, aruid;
    } ofLayer {layer_, appletGetAppletResourceUserId()};
    Result rc = serviceDispatchIn(vi, kOpenLayer, ofLayer, .in_send_pid = true, );
    if (R_FAILED(rc)) {
        LOG("shared screen: layer %llu not opened: 0x%x", static_cast<unsigned long long>(layer_), rc);
        return false;
    }
    if (R_FAILED(rc = serviceDispatchIn(vi, kConnect, layer_))) {
        LOG("shared screen: layer %llu not connected: 0x%x", static_cast<unsigned long long>(layer_), rc);
        serviceDispatchIn(vi, kCloseLayer, layer_);
        return false;
    }
    return true;
}

// The memory of buffer_, usable by the GPU of this program?
bool SharedScreen::openMemory() {
    Service* vi = viGetSession_ISystemDisplayService();
    const struct {
        u64 handle, aruid;
    } ofBuffer {buffer_, appletGetAppletResourceUserId()};
    static Pool pool;
    pool = {};
    struct {
        s32 id;
        u32 pad;
        u64 size;
    } mem {};
    const Result rc = serviceDispatchInOut(vi, kGetMemory, ofBuffer, mem,
        .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_Out | SfBufferAttr_FixedSize},
        .buffers = {{&pool, sizeof pool}},
        .in_send_pid = true, );
    if (R_FAILED(rc)) {
        LOG("shared screen: no memory: 0x%x", rc);
        return false;
    }
    bool ok = pool.count > 0 && pool.count <= s32(kSlots) && mem.size && mem.size <= 64 * 1024 * 1024;
    for (s32 i = 0; ok && i < pool.count; ++i) {
        const PoolSlot& p = pool.slots[i];
        ok = p.width == 1280 && p.height == 720 && p.size >= kSlotSize && p.offset + kSlotSize <= mem.size && p.offset % 0x10000 == 0;
        offsets_[i] = u32(p.offset);
    }
    if (!ok) {
        LOG("shared screen: not the layout it should have: %llu bytes, %d slots of %dx%d", static_cast<unsigned long long>(mem.size), pool.count,
            pool.slots[0].width, pool.slots[0].height);
        return false;
    }
    memoryId_ = u32(mem.id);
    size_ = mem.size;
    slots_ = u32(pool.count);
    return fits(memoryId_, size_);
}

bool SharedScreen::open() {
    if (open_) return true;
    if (hosversionBefore(8, 0, 0) || !serviceIsActive(viGetSession_ISystemDisplayService())) {
        LOG("shared screen: not on this console");
        return false;
    }
    buffer_ = earlyBuffer;
    layer_ = earlyLayer;
    if (layer_ && openLayer()) {
        open_ = openMemory();
        if (!open_) closeLayer();
    }
    refused_ = 0;
    LOG("shared screen: %s (layer %llu, %u places)", open_ ? "open" : "none", static_cast<unsigned long long>(layer_), slots_);
    return open_;
}

void SharedScreen::closeLayer() {
    Service* vi = viGetSession_ISystemDisplayService();
    serviceDispatchIn(vi, kDisconnect, layer_);
    serviceDispatchIn(vi, kCloseLayer, layer_);
}

void SharedScreen::close() {
    if (!open_) return;
    open_ = false;
    closeLayer();
}

bool SharedScreen::acquire(u32& slot) {
    Acquired out {};
    if (!open_) return false;
    if (const Result rc = serviceDispatchInOut(viGetSession_ISystemDisplayService(), kAcquire, layer_, out); R_FAILED(rc)) {
        if (++refused_ == 20) LOG("shared screen: no room to draw for a while: 0x%x", rc);  // a few times is normal after sleep or a game
        return false;
    }
    refused_ = 0;
    if (out.slot < 0 || out.slot >= s64(slots_)) return false;
    slot = u32(out.slot);
    // Still being shown: not worth waiting for.
    for (u32 i = 0; i < out.fence.num_fences && i < 4; ++i) {
        NvFence f = out.fence.fences[i];
        if (s32(f.id) >= 0 && R_FAILED(nvFenceWait(&f, 4000))) {
            cancel(slot);
            return false;
        }
    }
    return true;
}

bool SharedScreen::present(u32 slot, NvFence drawn) {
    Presented in {};
    nvMultiFenceCreate(&in.fence, &drawn);
    in.crop[2] = 1280;
    in.crop[3] = 720;
    in.swapInterval = 1;
    in.layer = layer_;
    in.slot = slot;
    const Result rc = serviceDispatchIn(viGetSession_ISystemDisplayService(), kPresent, in);
    if (R_FAILED(rc) && !std::exchange(notShown_, true)) LOG("shared screen: not shown: 0x%x", rc);
    return R_SUCCEEDED(rc);
}

void SharedScreen::cancel(u32 slot) {
    const struct {
        u64 layer;
        s64 slot;
    } in {layer_, s64(slot)};
    serviceDispatchIn(viGetSession_ISystemDisplayService(), kCancel, in);
}

// ---- Switch Frame Tap -------------------------------------------------------

bool FrameTap::ask() {
    const SmServiceName name = smEncodeName("sftap");
    if (!serviceIsActive(&srv_)) {
        // Opening one that is not there would wait for it forever.
        u8 there = 0;
        if (R_FAILED(tipcDispatchInOut(smGetServiceSessionTipc(), 65100, name, there)) || !(there & 1)) return false;
        if (R_FAILED(smGetServiceWrapper(&srv_, name))) return false;
    }
    struct Status {
        u32 version, state, enabled, more[9];
        u64 app;
        u32 excluded, flags;
    } st {};
    static_assert(sizeof(Status) == 64);
    if (R_FAILED(serviceDispatchOut(&srv_, 0, st))) {
        serviceClose(&srv_);
        return false;
    }
    constexpr u32 kWaitGame = 3, kStreaming = 4, kExcluded = 8;  // the states with a viewer
    if (!st.enabled || (st.state != kWaitGame && st.state != kStreaming && st.state != kExcluded)) return false;
    if (st.flags & 16) return true;
    if (!saidOff_) LOG("frame tap: somebody watches, but \"Stream the HOME menu\" is off there");
    saidOff_ = true;
    return false;
}

bool FrameTap::watched(u64 nowMs) {
    if (nowMs >= nextAt_) {
        nextAt_ = nowMs + 1000;
        if (ask()) {
            seen_ = true;
            seenAt_ = nowMs;
        } else if (seen_ && nowMs - seenAt_ > 5000) {  // it can be busy for a moment between two streams
            seen_ = false;
        }
    }
    return seen_;
}

void FrameTap::close() {
    if (serviceIsActive(&srv_)) serviceClose(&srv_);
    seen_ = false;
}

}  // namespace ltnx
