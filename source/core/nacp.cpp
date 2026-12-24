// Copyright (C) the sphaira authors (NormalizeNacpLangData), 2026 HolyJoey (the rest)
// SPDX-License-Identifier: GPL-3.0-only
// Adapted from sphaira, source/title_info.cpp, NormalizeNacpLangData (GPL-3.0).
// Changed for HolyLauncher by HolyJoey, December 2026.
#include "core/nacp.hpp"

#include <zlib.h>

#include <cstring>
#include <memory>

namespace ltnx {
namespace {

constexpr size_t kLanguageDataSize = 0x3000;  // 16 entries of 0x300
constexpr size_t kEntrySize = 0x300;
constexpr size_t kTitlesDataFormatOffset = 0x3215;
constexpr size_t kLegacyCount = 16;
constexpr size_t kDecompressedCount = 32;

}  // namespace

bool normalizeNacpLanguages(uint8_t* raw, size_t size) {
    if (size < kNacpSize || raw[kTitlesDataFormatOffset] != 1) return true;

    uint16_t compressed = uint16_t(raw[0] | raw[1] << 8);
    bool ok = compressed && compressed <= kLanguageDataSize - 2;

    auto out = std::make_unique<uint8_t[]>(kDecompressedCount * kEntrySize);
    std::memset(out.get(), 0, kDecompressedCount * kEntrySize);
    if (ok) {
        z_stream s {};
        ok = inflateInit2(&s, -15) == Z_OK;  // raw deflate
        if (ok) {
            s.next_in = raw + 2;
            s.avail_in = compressed;
            s.next_out = out.get();
            s.avail_out = kDecompressedCount * kEntrySize;
            ok = inflate(&s, Z_FINISH) == Z_STREAM_END;
            inflateEnd(&s);
        }
    }

    std::memset(raw, 0, kLanguageDataSize);
    raw[kTitlesDataFormatOffset] = 0;
    if (!ok) return false;

    bool legacy = false;
    for (size_t i = 0; i < kLegacyCount && !legacy; ++i) legacy = out[i * kEntrySize] != 0;
    if (legacy) {
        std::memcpy(raw, out.get(), kLanguageDataSize);  // keeps every language slot
    } else {
        for (size_t i = kLegacyCount; i < kDecompressedCount; ++i) {  // newer slots only
            if (out[i * kEntrySize]) {
                std::memcpy(raw, out.get() + i * kEntrySize, kEntrySize);
                break;
            }
        }
    }
    return true;
}

}  // namespace ltnx
