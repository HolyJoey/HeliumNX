// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// What the user changed about single apps: icon, cover, background, logo, hidden,
// and when HolyLauncher first saw them (for the "New" badge). /config/HolyLauncher/apps.json.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "core/catalog.hpp"

namespace ltnx {

enum class ArtKind { Hero, Cover, Logo };

struct AppLook {
    std::string picture;  // file name in /config/HolyLauncher/pictures; empty = the app's own icon
    std::string hero, cover, logo;  // likewise; empty = found automatically (core/art.hpp)
    const std::string& art(ArtKind k) const { return k == ArtKind::Hero ? hero : k == ArtKind::Cover ? cover : logo; }
    bool hidden = false;  // left out of All apps
    uint64_t firstSeen = 0;  // Unix time; 0 = there from the start
    bool opened = false;     // no longer new
    bool operator==(const AppLook&) const = default;
};

struct LookStore {
    std::map<std::string, AppLook> items;  // by entry key: every app ever seen
    bool fresh = true;                     // nothing was saved yet: no app is new

    const AppLook& get(const std::string& key) const;
    // Notes apps not seen before. True if there were any (save then).
    bool note(const std::vector<AppEntry>& catalog, uint64_t now);
    bool isNew(const std::string& key, uint64_t now) const;
};

constexpr uint64_t kNewSeconds = 7 * 86400;

bool parseLooks(std::string_view json, LookStore& out);
std::string serializeLooks(const LookStore& s);
LookStore loadLooks();
bool saveLooks(const LookStore& s);

// A bare file name: never a path out of the folder it is used in.
bool isPlainFileName(std::string_view name);

}  // namespace ltnx
