// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/import.hpp"

#include <dirent.h>

#include <vector>

#include "core/fs.hpp"
#include "core/log.hpp"

namespace ltnx {
namespace {

constexpr const char* kOld = "/config/TilesNX/";
constexpr const char* kNew = "/config/HolyLauncher/";
constexpr const char* kDone = "/config/HolyLauncher/imported.txt";

bool copy(const std::string& name) {
    if (fs::exists(kNew + name)) return false;
    std::string data;
    return fs::readFile(kOld + name, data, 32 * 1024 * 1024) && fs::writeFileAtomic(kNew + name, data);
}

}  // namespace

int importOldSettings(const std::string& sdRoot) {
    if (fs::exists(kDone) || !fs::exists("/config/TilesNX") || !fs::makeDirs("/config/HolyLauncher")) return 0;
    int copied = 0;
    for (const char* folder : {"pictures", "backgrounds", "icons"}) {
        DIR* d = opendir((sdRoot + kOld + folder).c_str());
        if (!d) continue;
        std::vector<std::string> names;
        while (const dirent* e = readdir(d))
            if (e->d_name[0] != '.') names.emplace_back(e->d_name);
        closedir(d);
        if (names.empty() || !fs::makeDirs(std::string(kNew) + folder)) continue;
        for (const auto& n : names) copied += copy(std::string(folder) + "/" + n);
    }
    for (const char* file : {"steamgriddb.txt", "apps.json", "history.json", "options.json", "state.json", "cache.json", "start.json", "settings.json"})
        copied += copy(file);
    fs::writeFileAtomic(kDone, "Settings came from /config/TilesNX. That folder is not used any more and can be deleted.\n");
    LOG("import: %d files from TilesNX", copied);
    return copied;
}

}  // namespace ltnx
