// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Reads a zip that is in memory: enough for the packages of the HB App Store.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace ltnx {

struct ZipFile {
    std::string name;
    uint32_t size = 0, packed = 0, crc = 0, at = 0;  // at: its local header
    int method = 0;                                  // 0 stored, 8 deflate
};
// False if it is not a zip this can read (encrypted, zip64, damaged).
bool listZip(std::string_view zip, std::vector<ZipFile>& out);
// Unpacks one file and checks it.
bool readZip(std::string_view zip, const ZipFile& f, std::string& out);

}  // namespace ltnx
