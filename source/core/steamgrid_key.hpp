// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// The user's own key for SteamGridDB: finding, checking and keeping it. It is never logged.
#pragma once

#include <string>
#include <string_view>

namespace ltnx {

// A key in a settings file of any kind: a word of 32 hex digits on or after a name
// with "steamgrid" or "sgdb" in it. Empty if there is none.
std::string findSteamGridKey(std::string_view text);
// What a person typed or pasted as their key, without the spaces around it. Empty if it is not one.
std::string cleanSteamGridKey(std::string_view text);
bool saveSteamGridKey(const std::string& key);
// From /config/HeliumNX/steamgriddb.txt.
std::string loadSteamGridKey();
// The one in the settings of CardsNX or SwitchU (read only), and of which. Only to offer it: it is saved when the user
// says so.
struct OtherKey {
    std::string key, from;
};
OtherKey otherSteamGridKey(const std::string& sdRoot);

}  // namespace ltnx
