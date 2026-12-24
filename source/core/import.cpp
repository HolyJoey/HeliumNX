// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/import.hpp"

#include <dirent.h>

#include <vector>

#include "core/fs.hpp"
#include "core/log.hpp"

namespace ltnx {
namespace {

constexpr const char* kNew = "/config/HeliumNX/";
constexpr const char* kDone = "/config/HeliumNX/imported.txt";

bool copy(const std::string& old, const std::string& name) {
    if (fs::exists(kNew + name)) return false;
    std::string data;
    return fs::readFile(old + name, data, 32 * 1024 * 1024) && fs::writeFileAtomic(kNew + name, data);
}

int copyFolder(const std::string& sdRoot, const std::string& old, const std::string& folder) {
    DIR* d = opendir((sdRoot + old + folder).c_str());
    if (!d) return 0;
    std::vector<std::string> names;
    while (const dirent* e = readdir(d))
        if (e->d_name[0] != '.') names.emplace_back(e->d_name);
    closedir(d);
    if (names.empty() || !fs::makeDirs(kNew + folder)) return 0;
    int copied = 0;
    for (const auto& n : names) copied += copy(old, fs::join(folder, n));
    return copied;
}

}  // namespace

Imported importOldSettings(const std::string& sdRoot) {
    Imported r;
    if (fs::exists(kDone)) return r;
    for (const char* name : {"HolyLauncher", "TilesNX"}) {
        const std::string old = "/config/" + std::string(name) + "/";
        if (!fs::exists("/config/" + std::string(name)) || !fs::makeDirs("/config/HeliumNX")) continue;
        // Not home/ and launch/: they are about files outside this folder. fs::installHomeMenu() takes over the first.
        for (const char* folder : {"pictures", "backgrounds", "icons", "art", "backups", "atmosphere"}) r.files += copyFolder(sdRoot, old, folder);
        for (const char* file : {"steamgriddb.txt", "apps.json", "history.json", "options.json", "state.json", "cache.json", "start.json", "playtimes.txt",
                                 "user.txt", "settings.json"})
            r.files += copy(old, file);
        fs::writeFileAtomic(kDone, "Settings came from /config/" + std::string(name) + ". That folder is not used any more and can be deleted.\n");
        LOG("import: %d files from %s", r.files, name);
        r.from = name;
        break;
    }
    return r;
}

}  // namespace ltnx
