// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Sysmodules in /atmosphere/contents, for Settings (view only until M8).
// Read only: nothing under /atmosphere is ever written here.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ltnx {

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

// Switch Frame Tap is there and starts with the console.
bool frameTapEnabled(const std::string& sdRoot);

}  // namespace ltnx
