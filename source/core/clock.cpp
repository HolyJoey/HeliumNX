// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/clock.hpp"
#include "core/http.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <mutex>

#ifdef __SWITCH__
#include <switch.h>

extern "C" void __libnx_init_time(void);  // NOLINT(bugprone-reserved-identifier): the name libnx has for it
#endif

namespace ltnx {

std::atomic<int>& clockJumps() {
    static std::atomic<int> jumps {0};
    return jumps;
}

bool rereadClock() {
#ifdef __SWITCH__
    static std::mutex one;
    const std::lock_guard lock(one);
    const std::time_t before = std::time(nullptr);
    if (R_FAILED(timeInitialize())) return false;
    u64 now = 0;
    const bool there = R_SUCCEEDED(timeGetCurrentTime(TimeType_Default, &now));
    if (there) {
        unsetenv("TZ");  // else the old time zone stays
        __libnx_init_time();
        tzset();
    }
    timeExit();
    const bool jumped = there && std::llabs(static_cast<long long>(std::time(nullptr)) - static_cast<long long>(before)) > 3600;
    if (jumped) ++clockJumps();
    return jumped;
#else
    return false;
#endif
}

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

namespace http {
std::string noAnswerText(bool certificateRefused, std::time_t now, const std::string& otherwise) {
    if (!certificateRefused) return otherwise;
    std::tm tm {};
    localtime_r(&now, &tm);
    char date[48];
    std::strftime(date, sizeof date, "%Y-%m-%d", &tm);
    return std::string("The console says it is ") + date + ". If that is wrong, set it under Date and time.";
}
}  // namespace http

}  // namespace ltnx
