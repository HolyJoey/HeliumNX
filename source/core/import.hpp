// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// The first start of HolyLauncher after TilesNX, its old name: brings over the settings, apps on
// the home screen, pictures and play time. The old folder is only read.
#pragma once

#include <string>

namespace ltnx {

// Number of files copied; 0 if there was nothing to do.
int importOldSettings(const std::string& sdRoot);

}  // namespace ltnx
