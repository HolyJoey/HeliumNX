// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/app_store.hpp"

#include <algorithm>
#include <cctype>

#include "core/json.hpp"
#include "core/release.hpp"
#include "core/text.hpp"
#include "core/versions.hpp"

namespace ltnx {
using json::str;

bool isPackageName(std::string_view s) {
    return !s.empty() && s.size() < 100 && s[0] != '.' && std::all_of(s.begin(), s.end(), [](unsigned char c) { return std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '+'; });
}

bool parseStore(std::string_view json, const std::vector<AppEntry>& apps, const std::map<std::string, std::string>& installed,
                std::vector<AppUpdate>& out) {
    const json::Doc doc(json);
    yyjson_val* packages = yyjson_obj_get(doc.root(), "packages");
    if (!yyjson_is_arr(packages)) return false;
    std::map<std::string, const AppEntry*> byPath;
    std::multimap<std::string, const AppEntry*> byFile;  // by file name: people move apps to other folders
    for (const auto& e : apps) {
        if (e.kind != AppEntry::Kind::Homebrew) continue;
        const std::string path = lower(e.nroPath);
        byPath.emplace(path, &e);
        byFile.emplace(path.substr(path.rfind('/') + 1), &e);
    }
    out.clear();
    auto consider = [&](const AppEntry& e, yyjson_val* p, const std::string& noted) {
        const std::string version = str(p, "version");
        const bool newer = noted.empty() ? newerVersion(version, e.version) : newerVersion(version, noted) && plain(version) != plain(e.version);
        if (newer) out.push_back({e.nroPath, e.name, version, str(p, "name"), lower(str(p, "md5")), str(p, "binary")});
    };
    size_t i = 0, n = 0;
    yyjson_val* p = nullptr;
    yyjson_arr_foreach(packages, i, n, p) {
        const std::string binary = lower(str(p, "binary")), title = plain(str(p, "title"));
        if (!binary.ends_with(".nro") || title.empty()) continue;
        if (const auto it = byPath.find(binary); it != byPath.end()) {
            const auto note = installed.find(str(p, "name"));
            const std::string name = plain(it->second->name);
            // Some packages are more than the app: their version says nothing about it, unless the store noted it.
            const bool same = !name.empty() && (title.find(name) != std::string::npos || name.find(title) != std::string::npos);
            if (note != installed.end()) consider(*it->second, p, note->second);
            else if (same) consider(*it->second, p, "");
            continue;
        }
        const auto [from, to] = byFile.equal_range(binary.substr(binary.rfind('/') + 1));
        for (auto it = from; it != to; ++it)
            if (plain(it->second->name) == title) consider(*it->second, p, "");
    }
    std::sort(out.begin(), out.end(), [](const AppUpdate& a, const AppUpdate& b) { return std::pair(lower(a.name), a.path) < std::pair(lower(b.name), b.path); });
    out.erase(std::unique(out.begin(), out.end(), [](const AppUpdate& a, const AppUpdate& b) { return a.path == b.path; }), out.end());
    return true;
}

Package findApp(const Zip& package, const AppUpdate& u, ZipFile& app) {
    std::vector<ZipFile> files;
    if (!package.list(files)) return Package::Damaged;
    const std::string wanted = lower(u.file);
    bool found = false;
    for (auto& f : files) {
        const std::string name = lower(f.name);
        if ("/" + name == wanted) app = std::move(f), found = true;
        else if (name != "info.json" && name != "manifest.install") return Package::MoreFiles;
    }
    return found && app.size <= kMaxNro ? Package::Ok : Package::Damaged;
}

}  // namespace ltnx
