// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/sysmodules.hpp"

#include <dirent.h>
#include <sys/stat.h>
#include <yyjson.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>

namespace ltnx {
namespace {

bool isDir(const std::string& p) {
    struct stat st {};
    return stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}
bool isFile(const std::string& p) {
    struct stat st {};
    return stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

std::string lower(std::string s) {
    for (auto& c : s) c = char(std::tolower(uint8_t(c)));
    return s;
}

// Reads a small file under the folder being scanned (read only, so the write guard is not involved).
bool readSmallFile(const std::string& path, std::string& out) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    out.clear();
    char buf[4096];
    size_t n;
    do {
        n = std::fread(buf, 1, sizeof buf, f);
        out.append(buf, n);
    } while (n == sizeof buf && out.size() < 64 * 1024);
    std::fclose(f);
    return true;
}

}  // namespace

std::vector<Sysmodule> scanSysmodules(const std::string& sdRoot) {
    std::vector<Sysmodule> out;
    const std::string base = sdRoot + "/atmosphere/contents";
    DIR* d = opendir(base.c_str());
    if (!d) return out;
    while (dirent* ent = readdir(d)) {
        std::string id = ent->d_name;
        if (id.size() != 16 || !std::all_of(id.begin(), id.end(), [](char c) { return std::isxdigit(uint8_t(c)); }))
            continue;
        std::string dir = base;
        dir.append("/").append(id);
        if (!isFile(dir + "/exefs.nsp")) continue;
        Sysmodule m;
        m.id = std::strtoull(id.c_str(), nullptr, 16);
        m.idText = id;
        for (auto& c : m.idText) c = char(std::toupper(uint8_t(c)));
        m.name = m.idText;
        std::string json;
        if (readSmallFile(dir + "/toolbox.json", json)) {
            m.hasToolbox = true;
            if (yyjson_doc* doc = yyjson_read(json.data(), json.size(), 0)) {
                if (const char* n = yyjson_get_str(yyjson_obj_get(yyjson_doc_get_root(doc), "name")); n && *n) m.name = n;
                yyjson_doc_free(doc);
            }
        }
        const bool hasFlags = isDir(dir + "/flags");
        if (!hasFlags && !m.hasToolbox) continue;  // maybe a game mod: not ours to show
        m.bootFlag = hasFlags && isFile(dir + "/flags/boot2.flag");
        out.push_back(std::move(m));
    }
    closedir(d);
    std::sort(out.begin(), out.end(), [](const Sysmodule& a, const Sysmodule& b) { return lower(a.name) < lower(b.name); });
    return out;
}

// Its launcher since 0.7.13, and the sysmodule itself before that.
bool frameTapEnabled(const std::string& sdRoot) {
    for (const char* id : {"0100000000000C21", "0100000000000C20"}) {
        const std::string dir = sdRoot + "/atmosphere/contents/" + id;
        if (isFile(dir + "/exefs.nsp") && isFile(dir + "/flags/boot2.flag")) return true;
    }
    return false;
}

}  // namespace ltnx
