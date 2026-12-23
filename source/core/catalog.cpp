#include "core/catalog.hpp"

#include <algorithm>
#include <cstdio>
#include <unordered_map>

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

std::string lower(const std::string& s) {
    std::string k = s;
    for (char& c : k) c = (c >= 'A' && c <= 'Z') ? char(c - 'A' + 'a') : c;
    return k;
}

}  // namespace

std::string gameKey(uint64_t appId) {
    char b[32];
    std::snprintf(b, sizeof b, "game:%016llX", static_cast<unsigned long long>(appId));
    return b;
}

std::string nroKey(const std::string& path) { return "nro:" + lower(path); }

std::string entryKey(const AppEntry& e) {
    switch (e.kind) {
        case AppEntry::Kind::Homebrew: return nroKey(e.nroPath);
        case AppEntry::Kind::Game: return gameKey(e.appId);
        case AppEntry::Kind::Builtin: return "builtin:" + e.nroPath;
    }
    return "";
}

std::vector<AppEntry> builtinEntries() {
    std::vector<AppEntry> out;
    for (auto [id, name] : {std::pair {"settings", "Settings"}, {"sdcard", "SD card"}, {"temperature", "Temperature"},
                            {"network", "Network"}}) {
        AppEntry e;
        e.kind = AppEntry::Kind::Builtin;
        e.nroPath = id;
        e.name = name;
        e.author = "TilesNX";
        out.push_back(std::move(e));
    }
    return out;
}

std::vector<AppEntry> withBuiltins(const std::vector<AppEntry>& catalog) {
    std::vector<AppEntry> out = catalog;
    for (auto& b : builtinEntries()) out.push_back(std::move(b));
    std::stable_sort(out.begin(), out.end(),
                     [](const AppEntry& a, const AppEntry& b) { return lower(a.name) < lower(b.name); });
    return out;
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
    for (const auto& n : nros) {
        AppEntry e;
        e.kind = AppEntry::Kind::Homebrew;
        e.name = n.meta.name.empty() ? nameFromPath(n.path) : n.meta.name;
        e.author = n.meta.author;
        e.version = n.meta.version;
        e.nroPath = n.path;
        e.icon = n.meta;
        byKey.emplace(matchKey(e.name), out.size());
        out.push_back(std::move(e));
    }

    int rank = 0;
    for (const auto& g : games) {
        ++rank;
        if (isForwarderId(g.appId)) {
            auto it = byKey.find(matchKey(g.name));
            if (it != byKey.end() && out[it->second].appId == 0) {
                out[it->second].appId = g.appId;  // one entry, launched as the NRO
                continue;
            }
        }
        AppEntry e;
        e.kind = AppEntry::Kind::Game;
        e.name = g.name;
        e.author = g.author;
        e.version = g.version;
        e.appId = g.appId;
        e.forwarder = isForwarderId(g.appId);
        e.rank = rank - 1;
        out.push_back(std::move(e));
    }

    std::stable_sort(out.begin(), out.end(), [](const AppEntry& a, const AppEntry& b) {
        return lower(a.name) < lower(b.name);
    });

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

}  // namespace ltnx
