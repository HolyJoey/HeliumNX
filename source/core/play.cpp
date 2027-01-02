// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/play.hpp"
#include "core/i18n.hpp"

namespace ltnx {
namespace {
constexpr uint64_t kDay = 86400;

uint32_t weight(const TileUsage& u, uint64_t now) {
    if (!u.last && !u.minutes) return 5;
    const uint64_t days = now > u.last ? (now - u.last) / kDay : 0;
    return days > 180 ? 5 : days > 60 ? 4 : days > 14 ? 2 : days > 3 ? 1 : 0;
}
}  // namespace

int pickGame(const std::vector<PlayItem>& items, uint64_t now, uint32_t random, std::set<std::string>& shown) {
    for (int round = 0; round < 2; ++round) {
        for (const bool lately : {false, true}) {  // what was played these days only when there is nothing else
            uint64_t total = 0;
            const auto of = [&](const PlayItem& i) { return !i.game || shown.contains(i.key) ? 0U : lately ? 1U : weight(i.usage, now); };
            for (const auto& i : items) total += of(i);
            if (!total) continue;
            uint64_t at = random % total;
            for (size_t i = 0; i < items.size(); ++i) {
                const uint32_t w = of(items[i]);
                if (at < w) {
                    shown.insert(items[i].key);
                    return int(i);
                }
                at -= w;
            }
        }
        // All were shown: start over, but not with the same one again.
        shown.clear();
    }
    return -1;
}

std::string hoursText(uint64_t minutes) { return minutes >= 60 ? std::to_string(minutes / 60) + " h" : std::to_string(minutes) + " min"; }

std::string pickReason(const TileUsage& u, uint64_t now, const std::string& as) {
    if (!u.last && !u.minutes) return as.empty() ? tr("Not played yet") : trf("Not played as {0} yet", as);
    std::string s;
    if (u.last) {
        const uint64_t days = now > u.last ? (now - u.last) / kDay : 0;
        const auto ago = [](uint64_t n, const char* unit) {
            return i18n::isRussian()
                ? trf("You played it {0} {1} ago", std::to_string(n), tr(unit))
                : "You played it " + std::to_string(n) + " " + unit + (n == 1 ? "" : "s") + " ago";
        };
        s = days == 0 ? tr("You played it in the last day") : days < 14 ? ago(days, "day") : days < 61 ? ago(days / 7, "week") : days < 730 ? ago(days / 30, "month") : ago(days / 365, "year");
    }
    if (u.minutes) s += (s.empty() ? "" : ", ") + hoursText(u.minutes) + tr(" in all");
    return s;
}

}  // namespace ltnx
