// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Based on Adubbz's nanovg-deko3d example (zlib), without its CApplication loop.
#include "gfx/dk_gfx.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <optional>

#include <nanovg.h>
#include <nanovg/framework/CMemPool.h>
#include <nanovg_dk.h>  // defines nvgCreateDk: include in this file only

#include "core/log.hpp"
#include "gfx/at_end.hpp"
#include "platform/nx/shared_screen.hpp"

namespace ltnx {
namespace {

constexpr unsigned kNumFramebuffers = 2;
constexpr unsigned kStaticCmdSize = 0x1000;
constexpr unsigned kCopyCmdSize = 0x8000;

uint32_t importId = 0;  // while the graphics library makes a block of memory that is not ours

void onDkError(void*, const char* context, DkResult result, const char* message) {
    LOG("deko3d: %s: result %d: %s", context, int(result), message ? message : "");
}

// The start of the graphics library's own fence, which has no function to read it.
struct FenceInside {
    uint32_t type;  // 1: made by signalFence
    uint32_t value;
    uint64_t gpuAddr;
    void* cpuAddr;
    void* device;
    NvFence fence;
};
static_assert(sizeof(FenceInside) <= sizeof(DkFence));

}  // namespace

// It can only use memory of this program. For the shared screen it gets the
// memory with that ID instead (see -Wl,--wrap in CMakeLists.txt).
extern "C" {
Result __real_nvMapCreate(NvMap* m, void* cpu, u32 size, u32 align, NvKind kind, bool cached);
Result __wrap_nvMapCreate(NvMap* m, void* cpu, u32 size, u32 align, NvKind kind, bool cached);
Result __wrap_nvMapCreate(NvMap* m, void* cpu, u32 size, u32 align, NvKind kind, bool cached) {
    return importId ? ltnx::loadSharedMemory(m, importId) : __real_nvMapCreate(m, cpu, size, align, kind, cached);
}
}

struct DkGfx::State {
    dk::UniqueDevice device;
    dk::UniqueQueue queue;

    std::optional<CMemPool> poolImages;
    std::optional<CMemPool> poolScreen;
    std::optional<CMemPool> poolCode;
    std::optional<CMemPool> poolData;
    std::optional<CMemPool> poolPassing;  // pictures that come and go
    std::optional<CMemPool> poolScratch;  // on their way to the GPU

    dk::UniqueCmdBuf cmdbuf;
    CMemPool::Handle cmdMem;

    CMemPool::Handle depthMem;
    CMemPool::Handle fbMem[kNumFramebuffers];
    dk::Image depth;
    dk::Image fb[kNumFramebuffers];
    DkCmdList fbCmdlists[kNumFramebuffers] {};
    dk::UniqueSwapchain swapchain;
    DkCmdList renderCmdlist {};

    std::optional<nvg::DkRenderer> renderer;
    NVGcontext* vg = nullptr;
    int slot = -1;

    SharedScreen* shared = nullptr;
    dk::UniqueMemBlock sharedMem;
    dk::Image sharedSlots[SharedScreen::kSlots];
    CMemPool::Handle copyMem;
    dk::UniqueCmdBuf copyBuf;
    DkCmdList copies[kNumFramebuffers][SharedScreen::kSlots] {};
    int last = -1;  // the framebuffer that was shown last
    float scale = 1;
};

DkGfx::DkGfx() : s_(std::make_unique<State>()) {
    State& s = *s_;
    s.device = dk::DeviceMaker{}.setCbDebug(onDkError).create();
    s.queue = dk::QueueMaker{s.device}.setFlags(DkQueueFlags_Graphics).create();

    // Pictures and NanoVG's font atlas. A pool keeps its empty blocks until trim().
    s.poolImages.emplace(s.device, DkMemBlockFlags_GpuCached | DkMemBlockFlags_Image, 8 * 1024 * 1024);
    s.poolCode.emplace(s.device, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached | DkMemBlockFlags_Code, 128 * 1024);
    s.poolData.emplace(s.device, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached, 1 * 1024 * 1024);

    s.poolPassing.emplace(s.device, DkMemBlockFlags_GpuCached | DkMemBlockFlags_Image, 8 * 1024 * 1024);
    s.poolPassing->setMemory(endMalloc);
    s.poolScratch.emplace(s.device, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached, 1 * 1024 * 1024);
    s.poolScratch->setMemory(endMalloc);

    s.cmdbuf = dk::CmdBufMaker{s.device}.create();
    s.cmdMem = s.poolData->allocate(kStaticCmdSize);
    s.cmdbuf.addMemory(s.cmdMem.getMemBlock(), s.cmdMem.getOffset(), s.cmdMem.getSize());

    makeScreen(kWidth, kHeight);
    s.renderer.emplace(kWidth, kHeight, s.device, s.queue, *s.poolImages, *s.poolCode, *s.poolData, *s.poolPassing, *s.poolScratch);
    s.vg = nvgCreateDk(&*s.renderer, NVG_ANTIALIAS | NVG_STENCIL_STROKES);
    if (!s.vg) LOG("gfx: nvgCreateDk failed");
}

// The framebuffers, in a pool of their own so that all of it is given back.
bool DkGfx::makeScreen(unsigned w, unsigned h) {
    State& s = *s_;
    // Stencil buffer: NanoVG fills paths with the stencil.
    dk::ImageLayout depthLayout;
    dk::ImageLayoutMaker{s.device}
        .setFlags(DkImageFlags_UsageRender | DkImageFlags_HwCompression)
        .setFormat(DkImageFormat_S8)
        .setDimensions(w, h)
        .initialize(depthLayout);
    dk::ImageLayout fbLayout;
    dk::ImageLayoutMaker{s.device}
        .setFlags(DkImageFlags_UsageRender | DkImageFlags_UsagePresent | DkImageFlags_Usage2DEngine | DkImageFlags_HwCompression)
        .setFormat(DkImageFormat_RGBA8_Unorm)
        .setDimensions(w, h)
        .initialize(fbLayout);

    const uint64_t align = std::max(depthLayout.getAlignment(), fbLayout.getAlignment());
    const auto rounded = [align](uint64_t size) { return (size + align - 1) / align * align; };
    const uint64_t all = rounded(depthLayout.getSize()) + kNumFramebuffers * rounded(fbLayout.getSize());
    s.poolScreen.emplace(s.device, DkMemBlockFlags_GpuCached | DkMemBlockFlags_Image, uint32_t(all));
    s.depthMem = s.poolScreen->allocate(uint32_t(rounded(depthLayout.getSize())), uint32_t(align));
    bool enough = bool(s.depthMem);
    for (auto& m : s.fbMem) {
        m = enough ? s.poolScreen->allocate(uint32_t(rounded(fbLayout.getSize())), uint32_t(align)) : CMemPool::Handle {};
        enough = enough && bool(m);
    }
    if (!enough) {
        LOG("gfx: no memory for %ux%u", w, h);
        s.poolScreen.reset();
        s.depthMem = {};
        for (auto& m : s.fbMem) m = {};
        return false;
    }
    s.depth.initialize(depthLayout, s.depthMem.getMemBlock(), s.depthMem.getOffset());

    std::array<DkImage const*, kNumFramebuffers> fbArray {};
    for (unsigned i = 0; i < kNumFramebuffers; ++i) {
        s.fb[i].initialize(fbLayout, s.fbMem[i].getMemBlock(), s.fbMem[i].getOffset());
        dk::ImageView color {s.fb[i]}, depth {s.depth};
        s.cmdbuf.bindRenderTargets(&color, &depth);
        s.fbCmdlists[i] = s.cmdbuf.finishList();
        fbArray[i] = &s.fb[i];
    }
    s.swapchain = dk::SwapchainMaker{s.device, nwindowGetDefault(), fbArray}.create();

    dk::RasterizerState rasterizer;
    dk::ColorState color;
    dk::ColorWriteState colorWrite;
    s.cmdbuf.setViewports(0, {{0.0f, 0.0f, float(w), float(h), 0.0f, 1.0f}});
    s.cmdbuf.setScissors(0, {{0, 0, w, h}});
    s.cmdbuf.clearColor(0, DkColorMask_RGBA, 3 / 255.0f, 52 / 255.0f, 59 / 255.0f, 1.0f);
    s.cmdbuf.clearDepthStencil(true, 1.0f, 0xFF, 0);
    s.cmdbuf.bindRasterizerState(rasterizer);
    s.cmdbuf.bindColorState(color);
    s.cmdbuf.bindColorWriteState(colorWrite);
    s.renderCmdlist = s.cmdbuf.finishList();
    s.scale = float(w) / float(kWidth);
    return true;
}

void DkGfx::dropScreen() {
    State& s = *s_;
    s.queue.waitIdle();
    s.cmdbuf.clear();  // starts again in the same memory
    forgetCopies();
    s.swapchain.destroy();
    for (auto& m : s.fbMem) m = {};
    s.depthMem = {};
    s.poolScreen.reset();
}

// Docked or not: only between two frames.
void DkGfx::fitScreen() {
    if (!changing()) return;
    triedTv_ = wantTv_;
    dropScreen();
    if (!wantTv_ || !makeScreen(1920, 1080)) makeScreen(kWidth, kHeight);
}

// The copies are of these framebuffers. The GPU must be done with them.
void DkGfx::forgetCopies() {
    State& s = *s_;
    s.last = -1;
    for (auto& of : s.copies)
        for (auto& c : of) c = 0;
    if (!s.copyBuf) return;
    s.copyBuf.clear();
}

void DkGfx::copyTo(SharedScreen* to) {
    State& s = *s_;
    if (to == s.shared) return;
    s.queue.waitIdle();
    forgetCopies();
    s.shared = to;
    if (!to) {
        s.sharedMem = nullptr;
        return;
    }
    if (!s.copyBuf) {
        s.copyMem = s.poolData->allocate(kCopyCmdSize, DK_CMDMEM_ALIGNMENT);
        s.copyBuf = dk::CmdBufMaker{s.device}.create();
        s.copyBuf.addMemory(s.copyMem.getMemBlock(), s.copyMem.getOffset(), s.copyMem.getSize());
    }
    // deko3d wants an address for the block, but this memory is the system's: __wrap_nvMapCreate gives
    // the block that memory by its ID, and nothing ever uses the address.
    void* const noAddress = reinterpret_cast<void*>(DK_MEMBLOCK_ALIGNMENT);
    importId = to->memoryId();
    s.sharedMem = dk::MemBlockMaker{s.device, to->size()}
                      .setFlags(DkMemBlockFlags_GpuCached | DkMemBlockFlags_Image)
                      .setStorage(noAddress)
                      .create();
    importId = 0;
    dk::ImageLayout layout;
    dk::ImageLayoutMaker{s.device}
        .setFlags(DkImageFlags_Usage2DEngine | DkImageFlags_CustomTileSize)
        .setTileSize(DkTileSize_SixteenGobs)
        .setFormat(DkImageFormat_RGBA8_Unorm)
        .setDimensions(kWidth, kHeight)
        .initialize(layout);
    for (unsigned i = 0; i < to->slots(); ++i) s.sharedSlots[i].initialize(layout, s.sharedMem, to->offset(i));
}

void DkGfx::copyAgain() {
    State& s = *s_;
    uint32_t slot = 0;
    missed_ = s.shared && s.last >= 0 && !s.shared->acquire(slot);
    if (!s.shared || s.last < 0 || missed_) return;
    DkCmdList& copy = s.copies[s.last][slot];
    if (!copy) {
        const dk::ImageView from {s.fb[s.last]}, to {s.sharedSlots[slot]};
        const auto w = uint32_t(float(kWidth) * s.scale), h = uint32_t(float(kHeight) * s.scale);
        s.copyBuf.barrier(DkBarrier_Full, DkInvalidateFlags_Image | DkInvalidateFlags_L2Cache);
        s.copyBuf.blitImage(from, DkImageRect {0, 0, 0, w, h, 1}, to, DkImageRect {0, 0, 0, kWidth, kHeight, 1}, w == kWidth ? DkBlitFlag_FilterNearest : DkBlitFlag_FilterLinear, 0);
        copy = s.copyBuf.finishList();
    }
    s.queue.submitCommands(copy);
    dk::Fence done;
    s.queue.signalFence(done, true);
    s.queue.flush();
    FenceInside in;
    std::memcpy(&in, &done, sizeof in);
    if (in.type == 1 && in.fence.id > 0 && in.fence.id < 192) {
        s.shared->present(slot, in.fence);
    } else {
        LOG("gfx: no fence for the shared screen (%u, %u)", in.type, in.fence.id);
        s.queue.waitIdle();
        s.shared->cancel(slot);
    }
}

uint64_t DkGfx::trim() {
    s_->queue.waitIdle();
    return s_->poolImages->trim() + s_->poolData->trim() + s_->poolPassing->trim() + s_->poolScratch->trim();
}

float DkGfx::scale() const { return s_->scale; }

DkGfx::~DkGfx() {
    State& s = *s_;
    s.queue.waitIdle();
    if (s.vg) nvgDeleteDk(s.vg);
    s.renderer.reset();
    copyTo(nullptr);
    dropScreen();
    if (s.copyBuf) s.copyMem.destroy();
    s.cmdMem.destroy();
    // The rest (command buffer, pools, queue, device) goes in reverse
    // declaration order when State is destroyed.
}

NVGcontext* DkGfx::nvg() const { return s_->vg; }

NVGcontext* DkGfx::beginFrame() {
    State& s = *s_;
    if (!s.vg) return nullptr;
    fitScreen();
    s.slot = s.queue.acquireImage(s.swapchain);
    s.queue.submitCommands(s.fbCmdlists[s.slot]);
    s.queue.submitCommands(s.renderCmdlist);
    nvgBeginFrame(s.vg, float(kWidth), float(kHeight), s.scale);
    return s.vg;
}

void DkGfx::endFrame() {
    State& s = *s_;
    if (!s.vg || s.slot < 0) return;
    nvgEndFrame(s.vg);
    s.queue.presentImage(s.swapchain, s.slot);
    s.last = s.slot;
    copyAgain();
    s.slot = -1;
}

}  // namespace ltnx
