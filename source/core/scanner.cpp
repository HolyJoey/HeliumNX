// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/scanner.hpp"

#include <dirent.h>
#include <sys/stat.h>

#include <strings.h>

#include "core/log.hpp"

namespace ltnx {
namespace {

bool isNroName(const char* name) {
    size_t n = std::char_traits<char>::length(name);
    return n > 4 && name[0] != '.' && strcasecmp(name + n - 4, ".nro") == 0;  // "._x.nro" = macOS junk
}

bool isDir(const std::string& real, const dirent* d) {
#ifdef DT_DIR
    if (d->d_type == DT_DIR) return true;
    if (d->d_type != DT_UNKNOWN) return false;
#endif
    struct stat st {};
    return stat(real.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

void addNro(const std::string& sdRoot, const std::string& sdPath, const NroCache* cache, std::vector<NroItem>& out) {
    NroItem item;
    item.path = sdPath;
    struct stat st {};
    if (stat((sdRoot + sdPath).c_str(), &st) == 0) {
        item.size = uint64_t(st.st_size);
        item.mtime = int64_t(st.st_mtime);
    }
    if (cache) {
        auto it = cache->find(sdPath);
        if (it != cache->end() && it->second.size == item.size && it->second.mtime == item.mtime) {
            out.push_back(it->second);
            return;
        }
    }
    item.status = parseNroFile(sdRoot + sdPath, item.meta);
    if (item.status != NroStatus::Ok && item.status != NroStatus::NoAssets) {
        LOG("scan: skipped %s: %s", sdPath.c_str(), nroStatusName(item.status));
        return;
    }
    out.push_back(std::move(item));
}

}  // namespace

std::vector<NroItem> scanNros(const std::string& sdRoot, const NroCache* cache) {
    std::vector<NroItem> out;
    DIR* top = opendir((sdRoot + "/switch").c_str());
    if (!top) {
        LOG("scan: cannot open /switch");
        return out;
    }
    std::vector<std::string> subdirs;
    while (dirent* d = readdir(top)) {
        std::string name = d->d_name;
        if (name == "." || name == "..") continue;
        std::string sdPath = "/switch/" + name;
        if (isDir(sdRoot + sdPath, d)) {
            if (strcasecmp(name.c_str(), "HeliumNX") != 0 && strcasecmp(name.c_str(), "HolyLauncher") != 0 && strcasecmp(name.c_str(), "TilesNX") != 0 && name[0] != '.') subdirs.push_back(sdPath);
        } else if (isNroName(d->d_name)) {
            addNro(sdRoot, sdPath, cache, out);
        }
    }
    closedir(top);

    for (const auto& dir : subdirs) {
        DIR* sub = opendir((sdRoot + dir).c_str());
        if (!sub) continue;
        while (dirent* d = readdir(sub)) {
            if (!isNroName(d->d_name)) continue;
            std::string sdPath = dir + "/" + d->d_name;
            if (!isDir(sdRoot + sdPath, d)) addNro(sdRoot, sdPath, cache, out);
        }
        closedir(sub);
    }
    return out;
}

}  // namespace ltnx
