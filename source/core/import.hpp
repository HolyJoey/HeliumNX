// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// The first start of HeliumNX after HolyLauncher (or TilesNX), its old names: brings over the settings,
// apps on the home screen, artwork, pictures and play time. The old folder is only read.
#pragma once

#include <string>

namespace ltnx {

struct Imported {
    std::string from;  // the old name; empty if there was nothing to do
    int files = 0;
};
Imported importOldSettings(const std::string& sdRoot);

}  // namespace ltnx
