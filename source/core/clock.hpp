// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Time, date and temperature the way the user set them (Settings > Clock).
#pragma once

#include <atomic>
#include <ctime>
#include <string>

#include "core/config.hpp"

namespace ltnx {

struct ClockText {
    std::string time;    // "18:05", "6:05", with seconds if asked and wanted
    std::string suffix;  // "AM" or "PM" on a 12-hour clock, else empty
};
ClockText clockText(const std::tm& tm, const AppSettings& s, bool withSeconds);
std::string dateText(const std::tm& tm, const AppSettings& s);  // "23 December" or "December 23"
std::string dayText(const std::tm& tm);                         // "Wednesday"
// Reads the console's clock and time zone again: the C library does that only once, when HeliumNX starts.
// True: the clock was more than an hour off. Any thread.
bool rereadClock();
// How often that was so. What was said about the internet before the last time is no longer true.
std::atomic<int>& clockJumps();
std::string temperatureText(float celsius, const AppSettings& s);  // "52 °C"

}  // namespace ltnx
