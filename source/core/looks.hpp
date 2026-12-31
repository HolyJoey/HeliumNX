// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// What the user changed about single apps: icon, cover, background, logo, hidden,
// and when HeliumNX first saw them (for the "New" badge). /config/HeliumNX/apps.json.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "core/catalog.hpp"

namespace ltnx {

enum class ArtKind { Hero, Cover, Logo, Card /* on the card of Stage; without one the background */ };

struct AppLook {
    std::string picture;  // file in /config/HeliumNX/pictures, or in one of its kPictureFolders ("icons/a.png"); empty = the app's own icon
    std::string hero, cover, logo;  // likewise; empty = found automatically (core/art.hpp)
    std::string card;     // likewise; empty = the background
    const std::string& art(ArtKind k) const { return k == ArtKind::Hero ? hero : k == ArtKind::Cover ? cover : k == ArtKind::Card ? card : logo; }
    std::string name;     // the name the user gave it; empty = its own
    int64_t game = 0;     // the game on SteamGridDB its artwork comes from, picked by the user; 0 = found by name
    std::string gameName;
    bool hidden = false;  // left out of All apps
    uint64_t firstSeen = 0;  // Unix time; 0 = there from the start
    bool opened = false;     // no longer new
    bool operator==(const AppLook&) const = default;
};

struct LookStore {
    std::map<std::string, AppLook> items;  // by entry key: every app ever seen
    bool fresh = true;                     // nothing was saved yet: no app is new

    std::map<std::string, std::string> names() const;  // those the user gave, by entry key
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

// A part of a picture that fills the screen: how far zoomed in (percent) and which part (per mille, as cropTo).
struct PictureCut {
    int zoom = 100, x = 500, y = 500;
    bool operator==(const PictureCut&) const = default;
};
// The file name of a cut of `base`, and back, so that it can be adjusted again from the whole picture.
std::string cutName(std::string base, const PictureCut& cut);
bool parseCutName(std::string_view name, std::string& base, PictureCut& cut);

// A bare file name: never a path out of the folder it is used in.
bool isPlainFileName(std::string_view name);

// The user's own pictures by kind, in /config/HeliumNX/pictures. What is not in one of them is for every kind.
inline constexpr std::string_view kPictureFolders[] = {"backgrounds/", "covers/", "logos/", "icons/"};
// "a.jpg", or "covers/a.jpg" with one of those folders.
bool isPictureFile(std::string_view file);
// "covers/" of "covers/a.jpg"; empty without a folder.
inline std::string_view folderOf(std::string_view file) { return file.substr(0, file.rfind('/') + 1); }

}  // namespace ltnx
