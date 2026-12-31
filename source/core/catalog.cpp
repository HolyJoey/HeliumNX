// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/catalog.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <unordered_map>

#include "core/text.hpp"

namespace ltnx {
namespace {

// Lowercase ASCII, spaces, dashes and underscores dropped: "NX-Shell" == "nx shell".
std::string matchKey(const std::string& s) {
    std::string k;
    for (char c : s) {
        if (c == ' ' || c == '-' || c == '_') continue;
        k += (c >= 'A' && c <= 'Z') ? char(c - 'A' + 'a') : c;
    }
    return k;
}

void sortByName(std::vector<AppEntry>& list) {
    std::stable_sort(list.begin(), list.end(), [](const AppEntry& a, const AppEntry& b) { return lower(a.name) < lower(b.name); });
}

}  // namespace

std::string nroPathFromForwarder(std::string_view text) {
    text = text.substr(0, text.find_first_of(std::string_view {"\r\n\0", 3}));
    while (!text.empty() && (text.front() == ' ' || text.front() == '"')) text.remove_prefix(1);
    while (!text.empty() && (text.back() == ' ' || text.back() == '"')) text.remove_suffix(1);
    if (lower(std::string(text.substr(0, 5))) == "sdmc:") text.remove_prefix(5);
    return text.empty() || text.front() != '/' ? std::string() : std::string(text);
}

std::string nroArgsFromForwarder(std::string_view text) {
    text = text.substr(0, text.find_first_of(std::string_view {"\r\n\0", 3}));
    text.remove_prefix(std::min(text.find_first_not_of(' '), text.size()));
    const bool quoted = !text.empty() && text.front() == '"';
    const size_t end = quoted ? text.find('"', 1) : text.find(' ');
    if (end == std::string_view::npos) return {};
    text.remove_prefix(end + 1);
    text.remove_prefix(std::min(text.find_first_not_of(' '), text.size()));
    while (!text.empty() && text.back() == ' ') text.remove_suffix(1);
    return std::string(text);
}

std::string gameKey(uint64_t appId) {
    char b[32];
    std::snprintf(b, sizeof b, "game:%016llX", static_cast<unsigned long long>(appId));
    return b;
}

std::string nroKey(const std::string& path) { return "nro:" + lower(path); }

std::string entryKey(const AppEntry& e) {
    return e.kind == AppEntry::Kind::Homebrew ? nroKey(e.nroPath) : gameKey(e.appId);
}

std::string nameFromPath(const std::string& path) {
    size_t slash = path.find_last_of('/');
    std::string file = slash == std::string::npos ? path : path.substr(slash + 1);
    if (file.size() > 4 && lower(file.substr(file.size() - 4)) == ".nro") file.resize(file.size() - 4);
    return file;
}

std::vector<AppEntry> buildCatalog(const std::vector<NroItem>& nros, const std::vector<GameInfo>& games) {
    std::vector<AppEntry> out;
    out.reserve(nros.size() + games.size());

    std::unordered_map<std::string, size_t> byKey;  // first NRO with this name
    std::unordered_map<std::string, size_t> byPath;
    for (const auto& n : nros) {
        AppEntry e;
        e.kind = AppEntry::Kind::Homebrew;
        e.name = n.meta.name.empty() ? nameFromPath(n.path) : n.meta.name;
        e.author = n.meta.author;
        e.version = n.meta.version;
        e.nroPath = n.path;
        e.icon = n.meta;
        byKey.emplace(matchKey(e.name), out.size());
        byPath.emplace(lower(e.nroPath), out.size());
        out.push_back(std::move(e));
    }

    int rank = 0;
    for (const auto& g : games) {
        ++rank;
        const bool opens = isForwarderId(g.appId) && !g.whole;
        if (opens) {
            const auto path = byPath.find(lower(g.nroPath));
            const auto name = byKey.find(matchKey(g.name));
            AppEntry* app = path != byPath.end() ? &out[path->second] : name != byKey.end() ? &out[name->second] : nullptr;
            if (app) {
                app->forwarders.push_back({g.appId, g.name});
                const bool first = app->appId == 0;
                if (first) app->appId = g.appId;
                if (first || g.nroArgs.empty()) continue;  // one entry, launched as the NRO
            }
        }
        AppEntry e;
        e.kind = AppEntry::Kind::Game;
        e.name = g.name;
        e.author = g.author;
        e.version = g.version;
        e.appId = g.appId;
        e.forwarder = opens || !g.nroPath.empty();  // some have the ID of a game
        e.nroPath = g.nroPath;
        e.nroArgs = g.nroArgs;
        if (e.forwarder) e.forwarders = {{g.appId, g.name}};
        e.rank = rank - 1;
        out.push_back(std::move(e));
    }

    sortByName(out);

    // Same name twice (two copies of an app): show the folder of each.
    std::unordered_map<std::string, int> seen;
    for (const auto& e : out)
        if (e.kind == AppEntry::Kind::Homebrew) seen[lower(e.name)]++;
    for (auto& e : out) {
        if (e.kind != AppEntry::Kind::Homebrew || seen[lower(e.name)] < 2) continue;
        size_t end = e.nroPath.find_last_of('/');
        size_t start = e.nroPath.find_last_of('/', end - 1);
        e.folder = (end != std::string::npos && start != std::string::npos && end > start)
                       ? e.nroPath.substr(start + 1, end - start - 1) : e.nroPath;
    }
    return out;
}

std::string folderNamedAfter(const std::string& name, const std::vector<std::string>& folders) {
    static constexpr const char* kRoman[] = {"i", "ii", "iii", "iv", "v", "vi", "vii", "viii", "ix", "x"};
    constexpr size_t kShortest = 4;  // less says nothing
    std::string whole, letters, digits, word;  // "grandtheftautov", "gtav", "gta5"
    for (size_t i = 0; i <= name.size(); ++i) {
        const unsigned char c = i < name.size() ? static_cast<unsigned char>(name[i]) : ' ';
        if (std::isalnum(c)) {
            word += char(std::tolower(c));
            continue;
        }
        if (c != ' ' && c != '-' && c != ':') continue;  // the ' in Luigi's
        if (word.empty()) continue;
        const auto* roman = std::find(std::begin(kRoman), std::end(kRoman), word);
        const bool number = !letters.empty() && roman != std::end(kRoman);
        whole += word;
        letters += number || std::isdigit(static_cast<unsigned char>(word[0])) ? word : word.substr(0, 1);
        digits += number ? std::to_string(roman - std::begin(kRoman) + 1) : std::isdigit(static_cast<unsigned char>(word[0])) ? word : word.substr(0, 1);
        word.clear();
    }
    for (const std::string* wanted : {&whole, &letters, &digits}) {
        if (wanted->size() < kShortest) continue;
        for (const auto& f : folders) {
            std::string key;
            for (const char c : f)
                if (std::isalnum(static_cast<unsigned char>(c))) key += char(std::tolower(static_cast<unsigned char>(c)));
            if (key == *wanted || key == *wanted + "nx" || key == *wanted + "switch" || key == *wanted + "port") return f;
        }
    }
    return {};
}

void applyNames(std::vector<AppEntry>& catalog, const std::map<std::string, std::string>& names) {
    for (auto& e : catalog) {
        if (!e.ownName.empty()) e.name = std::move(e.ownName), e.ownName.clear();
        const auto it = names.find(entryKey(e));
        if (it != names.end() && !it->second.empty() && it->second != e.name) e.ownName = std::move(e.name), e.name = it->second;
    }
    sortByName(catalog);
}

std::vector<uint64_t> forwardersOf(const AppEntry& e) {
    std::vector<uint64_t> ids;
    for (const Forwarder& f : e.forwarders) ids.push_back(f.id);
    return ids;
}

}  // namespace ltnx
