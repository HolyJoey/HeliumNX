// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/library.hpp"


#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <unordered_map>
#include <utility>

#include "core/fs.hpp"
#include "core/json.hpp"
#include "core/log.hpp"
#include "core/scanner.hpp"
#include "core/sysmodules.hpp"

namespace ltnx {
using json::str;

namespace {

constexpr const char* kCachePath = "/config/HeliumNX/cache.json";
constexpr int kCacheVersion = 4;  // 4: complete apps with a forwarder's ID

bool loadCache(std::vector<NroItem>& nros, std::vector<GameInfo>& games) {
    std::string text;
    if (!fs::readFile(kCachePath, text)) return false;
    const json::Doc doc(text);
    if (!doc) return false;
    yyjson_val* root = doc.root();
    bool ok = yyjson_get_int(yyjson_obj_get(root, "version")) == kCacheVersion;
    size_t i, max;
    yyjson_val* v;
    if (ok) yyjson_arr_foreach(yyjson_obj_get(root, "nros"), i, max, v) {
        NroItem n;
        n.path = str(yyjson_obj_get(v, "path"));
        n.size = yyjson_get_uint(yyjson_obj_get(v, "size"));
        n.mtime = yyjson_get_sint(yyjson_obj_get(v, "mtime"));
        n.status = yyjson_get_bool(yyjson_obj_get(v, "assets")) ? NroStatus::Ok : NroStatus::NoAssets;
        n.meta.name = str(yyjson_obj_get(v, "name"));
        n.meta.author = str(yyjson_obj_get(v, "author"));
        n.meta.version = str(yyjson_obj_get(v, "version"));
        n.meta.iconOffset = yyjson_get_uint(yyjson_obj_get(v, "iconOffset"));
        n.meta.iconSize = yyjson_get_uint(yyjson_obj_get(v, "iconSize"));
        if (!n.path.empty()) nros.push_back(std::move(n));
    }
    if (ok) yyjson_arr_foreach(yyjson_obj_get(root, "games"), i, max, v) {
        GameInfo g;
        g.appId = std::strtoull(str(yyjson_obj_get(v, "id")).c_str(), nullptr, 16);
        g.lastUpdated = yyjson_get_uint(yyjson_obj_get(v, "updated"));
        g.name = str(yyjson_obj_get(v, "name"));
        g.author = str(yyjson_obj_get(v, "author"));
        g.version = str(yyjson_obj_get(v, "version"));
        g.nroPath = str(yyjson_obj_get(v, "opens"));
        g.nroArgs = str(yyjson_obj_get(v, "with"));
        g.whole = yyjson_get_bool(yyjson_obj_get(v, "whole"));
        if (g.appId) games.push_back(std::move(g));
    }
    return ok;
}

std::string serializeCache(const std::vector<NroItem>& nros, const std::vector<GameInfo>& games) {
    yyjson_mut_doc* doc = yyjson_mut_doc_new(nullptr);
    yyjson_mut_val* root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);
    yyjson_mut_obj_add_int(doc, root, "version", kCacheVersion);
    yyjson_mut_val* an = yyjson_mut_obj_add_arr(doc, root, "nros");
    for (const auto& n : nros) {
        yyjson_mut_val* o = yyjson_mut_arr_add_obj(doc, an);
        yyjson_mut_obj_add_strcpy(doc, o, "path", n.path.c_str());
        yyjson_mut_obj_add_uint(doc, o, "size", n.size);
        yyjson_mut_obj_add_sint(doc, o, "mtime", n.mtime);
        yyjson_mut_obj_add_bool(doc, o, "assets", n.status == NroStatus::Ok);
        yyjson_mut_obj_add_strcpy(doc, o, "name", n.meta.name.c_str());
        yyjson_mut_obj_add_strcpy(doc, o, "author", n.meta.author.c_str());
        yyjson_mut_obj_add_strcpy(doc, o, "version", n.meta.version.c_str());
        yyjson_mut_obj_add_uint(doc, o, "iconOffset", n.meta.iconOffset);
        yyjson_mut_obj_add_uint(doc, o, "iconSize", n.meta.iconSize);
    }
    yyjson_mut_val* ag = yyjson_mut_obj_add_arr(doc, root, "games");
    for (const auto& g : games) {
        char id[24];
        std::snprintf(id, sizeof id, "%016" PRIX64, g.appId);
        yyjson_mut_val* o = yyjson_mut_arr_add_obj(doc, ag);
        yyjson_mut_obj_add_strcpy(doc, o, "id", id);
        yyjson_mut_obj_add_uint(doc, o, "updated", g.lastUpdated);
        yyjson_mut_obj_add_strcpy(doc, o, "name", g.name.c_str());
        yyjson_mut_obj_add_strcpy(doc, o, "author", g.author.c_str());
        yyjson_mut_obj_add_strcpy(doc, o, "version", g.version.c_str());
        if (!g.nroPath.empty()) yyjson_mut_obj_add_strcpy(doc, o, "opens", g.nroPath.c_str());
        if (!g.nroArgs.empty()) yyjson_mut_obj_add_strcpy(doc, o, "with", g.nroArgs.c_str());
        if (g.whole) yyjson_mut_obj_add_bool(doc, o, "whole", true);
    }
    return json::finish(doc, 0);
}

}  // namespace

std::string Library::gameIconPath(uint64_t appId) {
    char b[64];
    std::snprintf(b, sizeof b, "/config/HeliumNX/icons/%016" PRIX64 ".jpg", appId);
    return b;
}

void Library::start() {
    hadCache_ = loadCache(nros_, games_);
    if (hadCache_) catalog_ = buildCatalog(nros_, games_);
    LOG("library: cache %s, %zu NROs, %zu games", hadCache_ ? "loaded" : "missing", nros_.size(), games_.size());
    running_ = true;
    worker_ = std::thread([this] { work(); });
}

void Library::stop() {
    stop_ = true;
    if (worker_.joinable()) worker_.join();
    running_ = false;
}

void Library::rescan() {
    if (running_ || stop_) return;
    if (worker_.joinable()) worker_.join();
    running_ = true;
    worker_ = std::thread([this] { work(); });
}

void Library::setNames(std::map<std::string, std::string> names) {
    names_ = std::move(names);
    applyNames(catalog_, names_);
}

bool Library::poll() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!hasNew_) return false;
    catalog_ = std::move(next_);
    applyNames(catalog_, names_);
    hasNew_ = false;
    scanned_ = true;
    return true;
}

// So that a log says what the console runs. After the first scan: nobody waits for it.
void Library::tellSystem() {
    if (std::exchange(told_, true)) return;
    const SystemFacts f = p_.systemFacts();
    LOG("system: %s, Atmosph\xC3\xA8re %s, %s", f.firmware.empty() ? "?" : f.firmware.c_str(), f.atmosphere.empty() ? "?" : f.atmosphere.c_str(),
        f.storage.empty() ? "?" : f.storage.c_str());
    const auto running = [this](uint64_t id) {
        bool known = false;
        const bool on = p_.isProgramRunning(id, known);
        return known ? int(on) : -1;
    };
    for (const std::string& line : sysmoduleLines(scanSysmodules(p_.sdRoot()), running)) LOG("%s", line.c_str());
}

void Library::work() {
    p_.setupWorkerThread(0);
    const uint64_t t0 = p_.nowMs();
    NroCache cache;
    for (const auto& n : nros_) cache.emplace(n.path, n);
    std::vector<NroItem> nros = scanNros(p_.sdRoot(), &cache);
    const uint64_t t1 = p_.nowMs();

    std::unordered_map<uint64_t, const GameInfo*> known;
    for (const auto& g : games_) known.emplace(g.appId, &g);
    std::vector<GameInfo> games = p_.listGameRecords();
    int fetched = 0;
    std::vector<uint8_t> icon;
    for (auto& g : games) {
        if (stop_) break;
        auto it = known.find(g.appId);
        if (it != known.end() && it->second->lastUpdated == g.lastUpdated && fs::exists(gameIconPath(g.appId))) {
            uint64_t updated = g.lastUpdated;
            g = *it->second;
            g.lastUpdated = updated;
            continue;
        }
        GameInfo info;
        if (!p_.loadGameControl(g.appId, info, icon)) {
            char id[24];
            std::snprintf(id, sizeof id, "%016" PRIX64, g.appId);
            g.name = id;  // archived or broken: still launchable by ID
            continue;
        }
        g.name = info.name;
        g.author = info.author;
        g.version = info.version;
        if (!p_.forwarderTarget(g) && isForwarderId(g.appId)) LOG("library: %s %s", g.name.c_str(), g.whole ? "is a complete app" : "does not say what it opens");
        if (!icon.empty() && fs::makeDirs("/config/HeliumNX/icons"))
            fs::writeFileAtomic(gameIconPath(g.appId),
                                std::string_view(reinterpret_cast<const char*>(icon.data()), icon.size()));
        ++fetched;
    }
    const uint64_t t2 = p_.nowMs();

    if (!stop_) {
        std::string fresh = serializeCache(nros, games);
        bool changed = fresh != serializeCache(nros_, games_);
        if (changed) {
            fs::makeDirs("/config/HeliumNX");
            fs::writeFileAtomic(kCachePath, fresh);
        }
        auto cat = buildCatalog(nros, games);
        {
            std::lock_guard<std::mutex> lock(mutex_);
            next_ = std::move(cat);
            hasNew_ = true;  // also when unchanged: tells the UI the scan finished
        }
        nros_ = std::move(nros);
        games_ = std::move(games);
        LOG("library: scan %llu ms (%zu NROs), games %llu ms (%zu, %d read), %s",
            static_cast<unsigned long long>(t1 - t0), nros_.size(), static_cast<unsigned long long>(t2 - t1),
            games_.size(), fetched, changed ? "cache updated" : "no changes");
        tellSystem();
    }
    running_ = false;
}

}  // namespace ltnx
