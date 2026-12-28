// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Sysmodules in /atmosphere/contents, for Settings (view only until M8).
// Read only: nothing under /atmosphere is ever written here.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace ltnx {

constexpr uint64_t kEmuiibo = 0x0100000000000352;  // with it on, some consoles freeze when a game starts

struct Sysmodule {
    uint64_t id = 0;
    std::string idText;  // "420000000007E51A"
    std::string name;    // from toolbox.json, else the ID
    bool hasToolbox = false;
    bool bootFlag = false;  // flags/boot2.flag: starts at boot
};

// Folders with an exefs.nsp and a flags folder or toolbox.json, sorted by name.
// Others may be game mods, so they are left out (PLAN section 5).
std::vector<Sysmodule> scanSysmodules(const std::string& sdRoot);

// For the log: "sysmodules: Fizeau 0100000000000F12 (at boot, running), ...", in as many lines as it takes.
// `running`: 1 yes, 0 no, -1 not known.
std::vector<std::string> sysmoduleLines(const std::vector<Sysmodule>& mods, const std::function<int(uint64_t)>& running);

// What changes a game in /atmosphere/contents: "exefs, cheats". Empty: nothing.
std::string gameMods(const std::string& sdRoot, uint64_t appId);

// Switch Frame Tap is there and starts with the console.
bool frameTapEnabled(const std::string& sdRoot);

}  // namespace ltnx
