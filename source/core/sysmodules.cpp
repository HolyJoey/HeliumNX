// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/sysmodules.hpp"

#include <dirent.h>
#include <sys/stat.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cinttypes>
#include <cstdio>
#include <cstdlib>

#include "core/files.hpp"
#include "core/json.hpp"
#include "core/text.hpp"

namespace ltnx {
namespace {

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
            if (const json::Doc doc(json); doc) {
                if (const char* n = yyjson_get_str(yyjson_obj_get(doc.root(), "name")); n && *n) m.name = n;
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

std::vector<std::string> sysmoduleLines(const std::vector<Sysmodule>& mods, const std::function<int(uint64_t)>& running) {
    constexpr size_t kLine = 400, kName = 40;  // the log cuts a line off at 512
    if (mods.empty()) return {"sysmodules: none"};
    std::vector<std::string> lines;
    for (const Sysmodule& m : mods) {
        std::string item;
        if (m.name != m.idText) {
            for (const char c : m.name.substr(0, kName)) item += uint8_t(c) < 0x20 ? ' ' : c;
            item += ' ';
        }
        item += m.idText + (m.bootFlag ? " (at boot" : " (not at boot");
        if (const int on = running(m.id); on >= 0) item += on ? ", running" : ", not running";
        item += ')';
        if (lines.empty() || lines.back().size() + item.size() > kLine) lines.push_back("sysmodules: " + item);
        else lines.back().append(", ").append(item);
    }
    return lines;
}

std::string gameMods(const std::string& sdRoot, uint64_t appId) {
    std::array<char, 17> id {};
    std::snprintf(id.data(), id.size(), "%016" PRIX64, appId);
    const std::string dir = sdRoot + "/atmosphere/contents/" + id.data() + "/";
    std::string found;
    for (const char* part : {"exefs", "exefs.nsp", "romfs", "romfs.bin", "cheats"}) {
        struct stat st {};
        if (stat((dir + part).c_str(), &st) == 0) found.append(found.empty() ? "" : ", ").append(part);
    }
    return found;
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
