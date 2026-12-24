// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/clock.hpp"

#include <cmath>
#include <cstdio>

namespace ltnx {

ClockText clockText(const std::tm& tm, const AppSettings& s, bool withSeconds) {
    ClockText out;
    char buf[32];
    if (s.clock12) {
        const int h = tm.tm_hour % 12;
        std::snprintf(buf, sizeof buf, "%d:%02d", h ? h : 12, tm.tm_min);
        out.suffix = tm.tm_hour < 12 ? "AM" : "PM";
    } else {
        std::snprintf(buf, sizeof buf, "%02d:%02d", tm.tm_hour, tm.tm_min);
    }
    out.time = buf;
    if (withSeconds && s.clockSeconds) {
        std::snprintf(buf, sizeof buf, ":%02d", tm.tm_sec);
        out.time += buf;
    }
    return out;
}

std::string dateText(const std::tm& tm, const AppSettings& s) {
    char month[32];
    std::strftime(month, sizeof month, "%B", &tm);
    const std::string day = std::to_string(tm.tm_mday);
    return s.monthFirst ? month + (" " + day) : day + " " + month;
}

std::string dayText(const std::tm& tm) {
    char day[32];
    std::strftime(day, sizeof day, "%A", &tm);
    return day;
}

std::string temperatureText(float celsius, const AppSettings& s) {
    const float v = s.fahrenheit ? celsius * 9 / 5 + 32 : celsius;
    return std::to_string(std::lround(v)) + (s.fahrenheit ? " \xC2\xB0" "F" : " \xC2\xB0" "C");
}

}  // namespace ltnx
