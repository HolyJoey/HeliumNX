// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/steamgrid_key.hpp"

#include <dirent.h>
#include <sys/stat.h>

#include <algorithm>
#include <cctype>
#include <vector>

#include "core/fs.hpp"
#include "core/log.hpp"
#include "core/text.hpp"

namespace ltnx {
namespace {

// A word of exactly 32 hex digits that starts at or after `from` and before `to`.
std::string hexWord(std::string_view text, size_t from, size_t to) {
    to = std::min(to, text.size());
    size_t run = 0;
    for (size_t i = from; i <= to; ++i) {
        const bool hex = i < to && std::isxdigit(static_cast<unsigned char>(text[i]));
        if (hex) {
            ++run;
            continue;
        }
        const bool word = i < to && std::isalnum(static_cast<unsigned char>(text[i]));
        const bool before = i > run && std::isalnum(static_cast<unsigned char>(text[i - run - 1]));
        if (run == 32 && !word && !before) return std::string(text.substr(i - 32, 32));
        run = 0;
    }
    return {};
}

bool isSettingsFile(const std::string& name) {
    const std::string l = lower(name);
    static constexpr std::string_view kEndings[] = {".json", ".ini", ".cfg", ".conf", ".toml", ".txt"};
    return std::any_of(std::begin(kEndings), std::end(kEndings), [&](std::string_view ext) { return l.size() > ext.size() && l.ends_with(ext); });
}

std::string keyInFolder(const std::string& sdRoot, const std::string& folder, int depth) {
    std::vector<std::string> folders;
    std::string found;
    DIR* d = opendir((sdRoot + folder).c_str());
    if (!d) return {};
    while (const dirent* e = readdir(d)) {
        const std::string name = e->d_name;
        if (name == "." || name == "..") continue;
        std::string path = folder;
        path.append("/").append(name);
        struct stat st {};
        if (stat((sdRoot + path).c_str(), &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) {
            folders.push_back(path);
            continue;
        }
        std::string text;
        if (isSettingsFile(name) && fs::readFile(path, text, 1024 * 1024)) found = findSteamGridKey(text);
        if (!found.empty()) break;
    }
    closedir(d);
    for (const auto& f : folders) {
        if (!found.empty() || depth <= 0) break;
        found = keyInFolder(sdRoot, f, depth - 1);
    }
    return found;
}

}  // namespace

std::string findSteamGridKey(std::string_view text) {
    const std::string l = lower(text);
    for (std::string_view name : {"steamgrid", "steam_grid", "steam-grid", "sgdb"}) {
        for (size_t at = l.find(name); at != std::string::npos; at = l.find(name, at + 1))
            if (std::string key = hexWord(text, at, at + 160); !key.empty()) return key;
    }
    return {};
}

std::string cleanSteamGridKey(std::string_view text) {
    text = trim(text);
    return text.size() == 32 ? hexWord(text, 0, text.size()) : std::string();
}

bool saveSteamGridKey(const std::string& key) {
    return !key.empty() && fs::makeDirs("/config/HeliumNX") && fs::writeFileAtomic("/config/HeliumNX/steamgriddb.txt", key + "\n");
}

std::string loadSteamGridKey() {
    std::string text;
    return fs::readFile("/config/HeliumNX/steamgriddb.txt", text, 4096) ? hexWord(text, 0, text.size()) : std::string();
}

OtherKey otherSteamGridKey(const std::string& sdRoot) {
    constexpr struct { const char* folder; const char* app; } kPlaces[] = {{"/config/CardsNX", "CardsNX"}, {"/switch/CardsNX", "CardsNX"}, {"/config/SwitchU", "SwitchU"}};
    for (const auto& place : kPlaces)
        if (std::string key = keyInFolder(sdRoot, place.folder, 2); !key.empty()) return {std::move(key), place.app};
    return {};
}

}  // namespace ltnx
