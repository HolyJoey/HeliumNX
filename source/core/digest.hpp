// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Checksums of downloads: GitHub gives SHA-256, the HB App Store MD5.
#pragma once

#include <cstddef>
#include <string>

namespace ltnx {

std::string sha256Hex(const void* data, size_t size);  // 64 lowercase digits
std::string md5Hex(const void* data, size_t size);     // 32

}  // namespace ltnx
