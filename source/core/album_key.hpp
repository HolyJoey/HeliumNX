// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Atmosphère opens the homebrew menu in place of Nintendo's album, unless a button is held.
#pragma once

#include <string>
#include <string_view>

namespace ltnx {

// The button that gives the album itself ("R"), from the text of /atmosphere/config/override_config.ini
// (empty when there is no such file). Empty: it opens without one.
std::string albumButton(std::string_view ini);

}  // namespace ltnx
