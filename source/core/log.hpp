// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Log to log.txt next to HeliumNX.nro, where people look first. Each line is flushed so a crash keeps it.
#pragma once

#include <string>

namespace ltnx::log {

constexpr const char* kFile = "/switch/HeliumNX/log.txt";

// Opens the log (creating the folder). Rotates it to log.old.txt past 256 KB. The one of 0.9.24 and
// older, in /config/HeliumNX, moves along.
void open();
void close();
void keep();  // what was written so far is really on the card: also after a hard power-off
// What is in it now. The console cannot read a file that is open for writing, so it is closed for a moment.
std::string text();
void write(const char* fmt, ...) __attribute__((format(printf, 1, 2)));

}  // namespace ltnx::log

#define LOG(...) ::ltnx::log::write(__VA_ARGS__)
