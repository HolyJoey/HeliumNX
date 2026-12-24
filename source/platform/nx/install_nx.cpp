// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Puts games, updates and DLC in the console's own storage, with the services the system uses itself.
// The order of the steps and the calls libnx does not have were learned from sphaira (yati, GPL-3.0) by
// ITotalJustice, NaGaa95 and contributors.
#include "platform/nx/install_nx.hpp"

#include <switch.h>

#include <algorithm>
#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <utility>
#include <vector>

#include "core/log.hpp"

namespace ltnx {
namespace {

using nsp::ContentId;
using nsp::Meta;

constexpr u8 kInstalled = 3;  // what happened to a game, for its record
constexpr NcmStorageId kStorages[] = {NcmStorageId_SdCard, NcmStorageId_BuiltInUser};

struct Record {  // of what a game has, for ns
    NcmContentMetaKey key;
    u8 storage;
    u8 pad[7];
};
static_assert(sizeof(Record) == 0x18);

NcmContentId idOf(const ContentId& id) {
    NcmContentId c;
    std::copy(id.begin(), id.end(), c.c);
    return c;
}

class NxSink final : public nsp::Sink {
public:
    NxSink(bool toSd, std::function<bool(uint64_t)> inUse) : storage_(toSd ? NcmStorageId_SdCard : NcmStorageId_BuiltInUser), inUse_(std::move(inUse)) {}
    ~NxSink() override {
        for (const Part& p : parts_)
            if (!p.placed) ncmContentStorageDeletePlaceHolder(&content_, &p.holder);
        if (contentOpen_) ncmContentStorageClose(&content_);
        if (listOpen_) ncmContentMetaDatabaseClose(&list_);
        if (appsOpen_) serviceClose(&apps_);
        if (nsOpen_) nsExit();
        if (ncmOpen_) ncmExit();
    }

    bool open(std::string& error) {
        return step(ncmInitialize(), ncmOpen_, "content", error) && step(ncmOpenContentStorage(&content_, storage_), contentOpen_, "storage", error) &&
               step(ncmOpenContentMetaDatabase(&list_, storage_), listOpen_, "list", error) && step(nsInitialize(), nsOpen_, "ns", error) &&
               step(nsGetApplicationManagerInterface(&apps_), appsOpen_, "apps", error);
    }

    uint64_t freeSpace() override {
        s64 free = 0;
        return R_SUCCEEDED(ncmContentStorageGetFreeSpaceSize(&content_, &free)) && free > 0 ? u64(free) : 0;
    }
    uint32_t systemNow() override {
        const u32 v = hosversionGet();
        return HOSVER_MAJOR(v) << 26 | HOSVER_MINOR(v) << 20 | HOSVER_MICRO(v) << 16;
    }

    bool begin(const ContentId& id, uint64_t size, std::string& error) override {
        Part p {idOf(id), {}, size, false};
        if (!ok(ncmContentStorageGeneratePlaceHolderId(&content_, &p.holder), "place", error)) return false;
        if (!ok(ncmContentStorageCreatePlaceHolder(&content_, &p.id, &p.holder, s64(size)), "make room", error)) return false;
        parts_.push_back(p);
        at_ = 0;
        return true;
    }
    bool write(const uint8_t* data, size_t size, std::string& error) override {
        if (!ok(ncmContentStorageWritePlaceHolder(&content_, &parts_.back().holder, at_, data, size), "write", error)) return false;
        at_ += size;
        return true;
    }
    bool end(std::string&) override { return true; }

    bool readMeta(const ContentId& id, std::vector<uint8_t>& cnmt, std::string& error) override {
        const Part* p = find(idOf(id));
        if (!p) return false;
        char path[FS_MAX_PATH] {};
        if (hosversionAtLeast(3, 0, 0) && !ok(ncmContentStorageFlushPlaceHolder(&content_), "flush", error)) return false;
        if (!ok(ncmContentStorageGetPlaceHolderPath(&content_, path, sizeof path, &p->holder), "path", error)) return false;
        FsFileSystem fs {};
        if (!ok(fsOpenFileSystemWithId(&fs, 0, FsFileSystemType_ContentMeta, path, FsContentAttributes_All), "open the description", error)) return false;
        const Result rc = readFirst(fs, cnmt);
        fsFsClose(&fs);
        return ok(rc, "read the description", error);
    }

    bool ticket(const std::string& tik, const std::string& cert, std::string& error) override {
        Service es {};
        if (!ok(smGetService(&es, "es"), "tickets", error)) return false;
        const Result rc = serviceDispatch(&es, 1,  // ImportTicket
            .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_In, SfBufferAttr_HipcMapAlias | SfBufferAttr_In},
            .buffers = {{tik.data(), tik.size()}, {cert.data(), cert.size()}});
        serviceClose(&es);
        return ok(rc, "ticket", error);
    }

    bool commit(const Meta& m, std::string& error) override {
        const u64 app = m.appId();
        if (inUse_(app)) return error = "Close the game first, then install it again.", false;
        const NcmContentMetaKey key {m.id, m.version, m.type, NcmContentInstallType_Full, {}};
        std::vector<Old> old;
        if (!findOld(m, app, old, error)) return false;
        for (const Old& o : old)
            if (m.type == nsp::kPatch && o.key.version > m.version) return error = "A newer update is installed already.", false;

        // The new one first. Until it is on the list, whatever goes wrong is taken back.
        std::vector<NcmContentId> placed;
        const auto undo = [&] {
            for (const NcmContentId& id : placed) ncmContentStorageDelete(&content_, &id);
            return false;
        };
        std::vector<NcmContentId> all {idOf(m.own)};
        for (const Meta::Part& p : m.parts) all.push_back(idOf(p.id));
        for (const NcmContentId& id : all) {
            Part* p = find(id);
            if (!p) return error = "The file is not complete: a part of it is missing.", undo();
            if (p->placed) continue;  // two games in one package share it
            bool has = false;
            if (!ok(ncmContentStorageHas(&content_, &has, &id), "look", error)) return undo();
            // It is there already, and now also complete and checked: the fresh one takes its place.
            if (has && !ok(ncmContentStorageDelete(&content_, &id), "replace", error)) return undo();
            if (!ok(ncmContentStorageRegister(&content_, &id, &p->holder), "place", error)) return undo();
            p->placed = true;
            if (!has) placed.push_back(id);
        }
        if (!ok(ncmContentMetaDatabaseSet(&list_, &key, m.record.data(), m.record.size()), "list", error)) return undo();
        if (!ok(ncmContentMetaDatabaseCommit(&list_), "save the list", error)) return undo();
        const Record record {key, u8(storage_), {}};
        const struct { u8 event; u8 pad[7]; u64 app; } in {kInstalled, {}, app};
        if (!ok(serviceDispatchIn(&apps_, 16, in,  // PushApplicationRecord
                    .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_In}, .buffers = {{&record, sizeof record}}), "record", error)) return false;
        serviceDispatchIn(&apps_, 404, app);  // InvalidateApplicationControlCache: its name and icon may be new
        for (const Old& o : old) removeOld(o, key, all);
        if (hosversionAtLeast(6, 0, 0)) pushVersion(app, m);
        LOG("install: %016" PRIX64 " version %u, type %02x", m.id, m.version, m.type);
        return true;
    }

private:
    struct Part {
        NcmContentId id;
        NcmPlaceHolderId holder;
        u64 size;
        bool placed;
    };
    struct Old {
        NcmStorageId storage;
        NcmContentMetaKey key;
        std::vector<NcmContentInfo> parts;
    };

    static bool ok(Result rc, const char* what, std::string& error) {
        if (R_SUCCEEDED(rc)) return true;
        LOG("install: %s: 0x%x", what, rc);
        char text[96];
        std::snprintf(text, sizeof text, "The console refused it (%04d-%04d, %s).", 2000 + R_MODULE(rc), R_DESCRIPTION(rc), what);
        error = text;
        return false;
    }
    static bool step(Result rc, bool& open, const char* what, std::string& error) { return open = ok(rc, what, error); }

    Part* find(const NcmContentId& id) {
        const auto it = std::find_if(parts_.begin(), parts_.end(), [&](const Part& p) { return !std::memcmp(&p.id, &id, sizeof id); });
        return it == parts_.end() ? nullptr : &*it;
    }

    // The one file in it.
    static Result readFirst(FsFileSystem& fs, std::vector<uint8_t>& out) {
        FsDir dir {};
        char root[FS_MAX_PATH] = "/";
        Result rc = fsFsOpenDirectory(&fs, root, FsDirOpenMode_ReadFiles, &dir);
        if (R_FAILED(rc)) return rc;
        s64 n = 0;
        FsDirectoryEntry e {};
        rc = fsDirRead(&dir, &n, 1, &e);
        fsDirClose(&dir);
        constexpr s64 kMax = 4 * 1024 * 1024;
        if (R_SUCCEEDED(rc) && (n != 1 || e.file_size <= 0 || e.file_size > kMax)) rc = MAKERESULT(Module_Libnx, LibnxError_BadInput);
        if (R_FAILED(rc)) return rc;
        char path[FS_MAX_PATH] = "/";
        const size_t length = strnlen(e.name, sizeof path - 2);
        std::memcpy(path + 1, e.name, length);
        path[length + 1] = 0;
        FsFile f {};
        rc = fsFsOpenFile(&fs, path, FsOpenMode_Read, &f);
        if (R_FAILED(rc)) return rc;
        out.resize(size_t(e.file_size));
        u64 got = 0;
        rc = fsFileRead(&f, 0, out.data(), out.size(), FsReadOption_None, &got);
        fsFileClose(&f);
        out.resize(size_t(got));
        return rc;
    }

    // What this one takes the place of: any version of the same, and for an update all older ones.
    static bool findOld(const Meta& m, u64 app, std::vector<Old>& out, std::string& error) {
        const bool update = m.type == nsp::kPatch;
        for (const NcmStorageId storage : kStorages) {
            NcmContentMetaDatabase db {};
            if (R_FAILED(ncmOpenContentMetaDatabase(&db, storage))) continue;  // no SD card
            std::vector<NcmContentMetaKey> keys(64);
            s32 total = 0, n = 0;
            bool good = ok(ncmContentMetaDatabaseList(&db, &total, &n, keys.data(), s32(keys.size()), NcmContentMetaType(m.type), app, update ? 0 : m.id, update ? UINT64_MAX : m.id, NcmContentInstallType_Full), "look for the old one", error);
            keys.resize(size_t(std::max(good ? n : 0, 0)));
            for (const NcmContentMetaKey& key : keys) {
                Old o {storage, key, std::vector<NcmContentInfo>(256)};
                s32 count = 0, from = 0;
                std::vector<NcmContentInfo> page(256);
                o.parts.clear();
                do {
                    good = good && ok(ncmContentMetaDatabaseListContentInfo(&db, &count, page.data(), s32(page.size()), &key, from), "read the old one", error);
                    if (good) o.parts.insert(o.parts.end(), page.begin(), page.begin() + count);
                    from += count;
                } while (good && count == s32(page.size()));
                out.push_back(std::move(o));
            }
            ncmContentMetaDatabaseClose(&db);
            if (!good) return false;
        }
        return true;
    }

    // The new one works by now: what cannot be removed only takes space, so it is no failure.
    void removeOld(const Old& o, const NcmContentMetaKey& key, const std::vector<NcmContentId>& keep) const {
        const bool here = o.storage == storage_;
        NcmContentStorage content {};
        NcmContentMetaDatabase db {};
        if (R_FAILED(ncmOpenContentStorage(&content, o.storage))) return;
        if (R_SUCCEEDED(ncmOpenContentMetaDatabase(&db, o.storage))) {
            const bool same = here && !std::memcmp(&o.key, &key, sizeof key);  // its place on the list was taken over
            Result rc = 0;
            if (!same) {
                rc = ncmContentMetaDatabaseRemove(&db, &o.key);
                if (R_SUCCEEDED(rc)) rc = ncmContentMetaDatabaseCommit(&db);
            }
            for (const NcmContentInfo& i : o.parts) {
                const bool used = here && std::any_of(keep.begin(), keep.end(), [&](const NcmContentId& id) { return !std::memcmp(&id, &i.content_id, sizeof id); });
                if (R_SUCCEEDED(rc) && !used) ncmContentStorageDelete(&content, &i.content_id);
            }
            if (R_FAILED(rc)) LOG("install: the old version stays: 0x%x", rc);
            ncmContentMetaDatabaseClose(&db);
        }
        ncmContentStorageClose(&content);
    }

    // The version the console wants the game to be started with.
    static void pushVersion(u64 app, const Meta& m) {
        u32 version = m.type == nsp::kPatch ? m.version : 0;
        for (const NcmStorageId storage : kStorages) {
            NcmContentMetaDatabase db {};
            if (R_FAILED(ncmOpenContentMetaDatabase(&db, storage))) continue;
            NcmContentMetaKey keys[16] {};
            s32 total = 0, n = 0;
            if (R_SUCCEEDED(ncmContentMetaDatabaseList(&db, &total, &n, keys, 16, NcmContentMetaType_Patch, app, 0, UINT64_MAX, NcmContentInstallType_Full)))
                for (s32 i = 0; i < std::min(n, 16); ++i) version = std::max(version, keys[i].version);
            ncmContentMetaDatabaseClose(&db);
        }
        Result rc = avmInitialize();
        if (R_SUCCEEDED(rc)) {
            rc = avmPushLaunchVersion(app, version);
            avmExit();
        }
        if (R_FAILED(rc)) LOG("install: launch version: 0x%x", rc);
    }

    NcmStorageId storage_;
    std::function<bool(uint64_t)> inUse_;
    bool ncmOpen_ = false, contentOpen_ = false, listOpen_ = false, nsOpen_ = false, appsOpen_ = false;
    NcmContentStorage content_ {};
    NcmContentMetaDatabase list_ {};
    Service apps_ {};
    std::vector<Part> parts_;
    u64 at_ = 0;  // in the last of them
};

}  // namespace

std::unique_ptr<nsp::Sink> openInstallSink(bool toSd, std::function<bool(uint64_t)> inUse, std::string& error) {
    auto sink = std::make_unique<NxSink>(toSd, std::move(inUse));
    if (!sink->open(error)) return nullptr;
    return sink;
}

}  // namespace ltnx
