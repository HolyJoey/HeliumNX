// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/versions.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <optional>
#include <vector>

#include "core/text.hpp"

namespace ltnx {
namespace {

struct Version {
    std::vector<uint64_t> parts;
    std::string digits;
    bool date = false;
};

// The numbers a version starts with: "v1.2-beta" is 1.2. Nothing if it starts with a word.
std::optional<Version> versionOf(std::string_view s) {
    while (!s.empty() && s[0] == ' ') s.remove_prefix(1);
    if (!s.empty() && (s[0] == 'v' || s[0] == 'V')) s.remove_prefix(1);
    Version v;
    size_t i = 0;
    while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) {
        uint64_t n = 0;
        for (; i < s.size() && std::isdigit(static_cast<unsigned char>(s[i])); ++i) {
            n = std::min<uint64_t>(n * 10 + uint64_t(s[i] - '0'), 1'000'000'000'000);
            v.digits += s[i];
        }
        v.parts.push_back(n);
        if (i < s.size() && (s[i] == '.' || s[i] == '/' || s[i] == '_')) ++i;
    }
    if (v.parts.empty()) return {};
    auto year = [](uint64_t n) { return n >= 2000 && n < 2100; };
    if (v.parts.size() == 3 && year(v.parts[2]) && !year(v.parts[0])) std::rotate(v.parts.begin(), v.parts.begin() + 2, v.parts.end());
    v.date = year(v.parts[0]);
    while (v.parts.size() > 1 && v.parts.back() == 0) v.parts.pop_back();
    return v;
}

}  // namespace

bool newerVersion(std::string_view latest, std::string_view installed) {
    const auto a = versionOf(latest), b = versionOf(installed);
    if (!a || !b || a->date != b->date || a->digits == b->digits) return false;
    return a->parts > b->parts;
}

bool isVersion(std::string_view s) { return versionOf(s).has_value(); }

std::string plain(std::string_view s) {
    std::string out;
    for (const char c : s)
        if (std::isalnum(static_cast<unsigned char>(c))) out += lower(c);
    return out;
}

}  // namespace ltnx
