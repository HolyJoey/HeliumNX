// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// An installed game with other CPU cores or address space, for one start. The game keeps its own
// program; only the settings file beside it (main.npdm) is ours, see fs::placeGameSettings.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace ltnx {

// What a game's process looks like by itself. HeliumNX, as the HOME menu, notes it at a normal start.
struct GameShape {
    uint64_t id = 0;
    int cores = 3;
    int addressSpace = 39;        // 32, 36 or 39 (bits). 32: the game itself is 32-bit too
    bool noAlias = false;         // 32-bit without the reserved part
    uint64_t systemResource = 0;  // memory it set aside for its own page tables: only works with 39-bit
};

bool loadGameShape(uint64_t id, GameShape& out);
bool saveGameShape(const GameShape& shape);  // writes only when something changed

// Why this game cannot start with these (0 = its own); empty when it can.
std::string gameShapeProblem(const GameShape& shape, int cores, int addressSpace);

// The settings file for that start: `base` (the one of the homebrew loader, which allows everything)
// with the game's ID and shape. False if `base` is not a valid one.
bool buildGameNpdm(std::string_view base, const GameShape& shape, int cores, int addressSpace, std::string& out);

}  // namespace ltnx
