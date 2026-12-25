// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Small helpers for text, used everywhere.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace ltnx {

// A to Z only: all other letters stay as they are.
constexpr char lower(char c) { return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c; }
inline std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = lower(c);
    return out;
}

// Without the spaces, tabs and line ends around it.
constexpr std::string_view trim(std::string_view s) {
    constexpr std::string_view blank = " \t\r\n";
    const size_t from = s.find_first_not_of(blank);
    return from == std::string_view::npos ? std::string_view {} : s.substr(from, s.find_last_not_of(blank) - from + 1);
}

// Does a file name end in this, big or small letters? The ending in small ones: ".nro".
constexpr bool hasEnding(std::string_view name, std::string_view ending) {
    if (name.size() <= ending.size()) return false;
    name.remove_prefix(name.size() - ending.size());
    for (size_t i = 0; i < ending.size(); ++i)
        if (lower(name[i]) != ending[i]) return false;
    return true;
}
constexpr bool isPictureName(std::string_view name) { return hasEnding(name, ".png") || hasEnding(name, ".jpg") || hasEnding(name, ".jpeg"); }

// Bytes as small hex digits, and back: `size` bytes, or false.
inline std::string toHex(const void* data, size_t size) {
    constexpr char digits[] = "0123456789abcdef";
    const auto* p = static_cast<const uint8_t*>(data);
    std::string out;
    out.reserve(size * 2);
    for (size_t i = 0; i < size; ++i) out += digits[p[i] >> 4], out += digits[p[i] & 15];
    return out;
}
inline bool fromHex(std::string_view text, void* to, size_t size) {
    if (text.size() != size * 2) return false;
    auto* out = static_cast<uint8_t*>(to);
    for (size_t i = 0; i < text.size(); ++i) {
        const char c = lower(text[i]);
        const int v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
        if (v < 0) return false;
        out[i / 2] = uint8_t(i % 2 ? out[i / 2] | v : v << 4);
    }
    return true;
}

}  // namespace ltnx
