// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/card_files.hpp"

#include <dirent.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "core/log.hpp"

namespace ltnx::card {

bool isGoodName(std::string_view name) {
    if (name.empty() || name.size() > 255 || name == "." || name == "..") return false;
    if (name.back() == ' ' || name.back() == '.') return false;  // FAT drops them: another name than asked for
    for (char c : name)
        if (uint8_t(c) < 0x20 || std::strchr("/\\:*?\"<>|", c)) return false;
    return true;
}

bool holdsGames(const std::string& path) {
    const auto same = [](std::string_view a, const char* b) { return a.size() == std::strlen(b) && strncasecmp(a.data(), b, a.size()) == 0; };
    std::vector<std::string_view> parts;
    for (std::string_view rest = path; !rest.empty();) {
        rest.remove_prefix(1);  // the slash
        const size_t end = std::min(rest.find('/'), rest.size());
        parts.push_back(rest.substr(0, end));
        rest.remove_prefix(end);
    }
    if (parts.size() == 1) return same(parts[0], "Nintendo") || same(parts[0], "emuMMC");
    if (parts.empty() || !same(parts[0], "emuMMC")) return false;
    return parts.size() == 2 || (parts.size() == 3 && same(parts[2], "Nintendo"));
}

bool isOwnFile(const std::string& path) {
    const std::string own = "/switch/HeliumNX/HeliumNX.nro";
    return !path.empty() && path.size() <= own.size() && strncasecmp(path.c_str(), own.c_str(), path.size()) == 0 &&
           (path.size() == own.size() || own[path.size()] == '/');
}

std::string nameOnCard(const std::string& realFolder, const std::string& name) {
    std::string found = name;
    DIR* d = opendir(realFolder.c_str());
    if (!d) return found;
    while (const dirent* e = readdir(d)) {
        if (name == e->d_name) {
            found = name;
            break;
        }
        if (strcasecmp(name.c_str(), e->d_name) == 0) found = e->d_name;
    }
    closedir(d);
    return found;
}

bool putInPlace(const std::string& part, const std::string& to, const std::string& aside) {
    struct stat st {};
    const bool old = stat(to.c_str(), &st) == 0;
    std::remove(aside.c_str());
    if (old && std::rename(to.c_str(), aside.c_str()) != 0) return false;  // in use
    if (std::rename(part.c_str(), to.c_str()) != 0) {
        if (old && std::rename(aside.c_str(), to.c_str()) != 0) LOG("files: %s could not be put back, it is %s", to.c_str(), aside.c_str());
        return false;
    }
    std::remove(aside.c_str());
    return true;
}

bool removeTree(const std::string& realPath, int depth) {
    struct stat st {};
    if (stat(realPath.c_str(), &st) != 0) return false;
    if (!S_ISDIR(st.st_mode)) return std::remove(realPath.c_str()) == 0;
    if (depth > 64) return false;
    std::vector<std::string> names;  // first all of them: a folder that changes while it is read can skip some
    DIR* d = opendir(realPath.c_str());
    if (!d) return false;
    while (const dirent* e = readdir(d))
        if (std::strcmp(e->d_name, ".") != 0 && std::strcmp(e->d_name, "..") != 0) names.emplace_back(e->d_name);
    closedir(d);
    bool all = true;
    for (const auto& n : names) all = removeTree(realPath + "/" + n, depth + 1) && all;
    return all && rmdir(realPath.c_str()) == 0;
}

}  // namespace ltnx::card
