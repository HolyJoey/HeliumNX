// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/clock.hpp"
#include "core/http.hpp"
#include "core/i18n.hpp"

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
    if (i18n::isRussian()) {
        static constexpr const char* kRuMonths[] = {
            "\xD1\x8F\xD0\xBD\xD0\xB2\xD0\xB0\xD1\x80\xD1\x8F", "\xD1\x84\xD0\xB5\xD0\xB2\xD1\x80\xD0\xB0\xD0\xBB\xD1\x8F",
            "\xD0\xBC\xD0\xB0\xD1\x80\xD1\x82\xD0\xB0", "\xD0\xB0\xD0\xBF\xD1\x80\xD0\xB5\xD0\xBB\xD1\x8F",
            "\xD0\xBC\xD0\xB0\xD1\x8F", "\xD0\xB8\xD1\x8E\xD0\xBD\xD1\x8F",
            "\xD0\xB8\xD1\x8E\xD0\xBB\xD1\x8F", "\xD0\xB0\xD0\xB2\xD0\xB3\xD1\x83\xD1\x81\xD1\x82\xD0\xB0",
            "\xD1\x81\xD0\xB5\xD0\xBD\xD1\x82\xD1\x8F\xD0\xB1\xD1\x80\xD1\x8F", "\xD0\xBE\xD0\xBA\xD1\x82\xD1\x8F\xD0\xB1\xD1\x80\xD1\x8F",
            "\xD0\xBD\xD0\xBE\xD1\x8F\xD0\xB1\xD1\x80\xD1\x8F", "\xD0\xB4\xD0\xB5\xD0\xBA\xD0\xB0\xD0\xB1\xD1\x80\xD1\x8F"};
        const char* month = tm.tm_mon >= 0 && tm.tm_mon < 12 ? kRuMonths[tm.tm_mon] : "";
        const std::string day = std::to_string(tm.tm_mday);
        return s.monthFirst ? std::string(month) + " " + day : day + " " + month;
    }
    char month[32];
    std::strftime(month, sizeof month, "%B", &tm);
    const std::string day = std::to_string(tm.tm_mday);
    return s.monthFirst ? month + (" " + day) : day + " " + month;
}

std::string dayText(const std::tm& tm) {
    if (i18n::isRussian()) {
        static constexpr const char* kRuDays[] = {
            "\xD0\x92\xD0\xBE\xD1\x81\xD0\xBA\xD1\x80\xD0\xB5\xD1\x81\xD0\xB5\xD0\xBD\xD1\x8C\xD0\xB5",
            "\xD0\x9F\xD0\xBE\xD0\xBD\xD0\xB5\xD0\xB4\xD0\xB5\xD0\xBB\xD1\x8C\xD0\xBD\xD0\xB8\xD0\xBA",
            "\xD0\x92\xD1\x82\xD0\xBE\xD1\x80\xD0\xBD\xD0\xB8\xD0\xBA",
            "\xD0\xA1\xD1\x80\xD0\xB5\xD0\xB4\xD0\xB0",
            "\xD0\xA7\xD0\xB5\xD1\x82\xD0\xB2\xD0\xB5\xD1\x80\xD0\xB3",
            "\xD0\x9F\xD1\x8F\xD1\x82\xD0\xBD\xD0\xB8\xD1\x86\xD0\xB0",
            "\xD0\xA1\xD1\x83\xD0\xB1\xD0\xB1\xD0\xBE\xD1\x82\xD0\xB0"};
        return tm.tm_wday >= 0 && tm.tm_wday < 7 ? kRuDays[tm.tm_wday] : "";
    }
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
    return tr("The console says it is ") + std::string(date) + tr(". If that is wrong, set it under Date and time.");
}
}  // namespace http

}  // namespace ltnx
