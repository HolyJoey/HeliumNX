// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Comparing the versions of apps, which everyone writes in another way.
#pragma once

#include <string>
#include <string_view>

namespace ltnx {

// Is `latest` newer than `installed`? False when the two cannot be compared (a date and a number, no digits).
// "4.01" and "4.0.1" are the same: homebrew often says it differently in the store and in the app.
bool newerVersion(std::string_view latest, std::string_view installed);
// Does it start with a number, or a "v" and a number?
bool isVersion(std::string_view s);
// Only the letters and digits, small: to compare names and versions.
std::string plain(std::string_view s);

}  // namespace ltnx
