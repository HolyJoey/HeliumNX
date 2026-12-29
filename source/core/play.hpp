// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// "Pick for me": which game to suggest, and why.
#pragma once

#include <cstdint>
#include <set>
#include <string>
#include <vector>

#include "core/config.hpp"

namespace ltnx {

struct PlayItem {
    std::string key;
    TileUsage usage;
    bool game = false;  // tools are listed, never suggested
    bool byOthers = false;  // played, but not (or not surely) by the user whose times these are
};
// One of the games, mostly those not played yet or not for long. random: any number.
// shown: those it said before; when all were, it starts over (and forgets them). -1: there are no games.
int pickGame(const std::vector<PlayItem>& items, uint64_t now, uint32_t random, std::set<std::string>& shown);
// "Not played yet", "You played it 5 months ago, 21 h in all"
// as: the name of the user, when it was played but not by that one
std::string pickReason(const TileUsage& usage, uint64_t now, const std::string& as = {});
std::string hoursText(uint64_t minutes);  // "21 h", "35 min"

}  // namespace ltnx
