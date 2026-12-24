// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Log to /config/HolyLauncher/log.txt. Each line is flushed so a crash keeps it.
#pragma once

#include <string>

namespace ltnx::log {

// Opens the log (creating the folder). Rotates it to log.old.txt past 256 KB.
void open();
void close();
// What is in it now. The console cannot read a file that is open for writing, so it is closed for a moment.
std::string text();
void write(const char* fmt, ...) __attribute__((format(printf, 1, 2)));

}  // namespace ltnx::log

#define LOG(...) ::ltnx::log::write(__VA_ARGS__)
