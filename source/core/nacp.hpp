// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// NACP helpers.
#pragma once

#include <cstddef>
#include <cstdint>

namespace ltnx {

constexpr size_t kNacpSize = 0x4000;

// Since HOS 21.0.0 the 16 name/author entries (0x3000 bytes) can be stored
// deflate-compressed, with a flag at 0x3215. Decompresses them in place so the
// classic layout (and libnx's nacpGetLanguageEntry) works. Returns false if the
// data was compressed but could not be unpacked (the names are then cleared).
bool normalizeNacpLanguages(uint8_t* nacp, size_t size);

}  // namespace ltnx
