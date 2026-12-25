// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Reads a zip piece by piece, wherever it is: enough for the packages of the HB App Store.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace ltnx {

struct ZipFile {
    std::string name;
    uint32_t size = 0, packed = 0, crc = 0, at = 0;  // at: its local header
    int method = 0;                                  // 0 stored, 8 deflate
};

class Zip {
public:
    using Read = std::function<bool(uint64_t at, void* to, size_t size)>;  // false if it cannot give all of it
    using Write = std::function<bool(const void* data, size_t size)>;
    Zip(uint64_t size, Read read) : size_(size), read_(std::move(read)) {}

    // False if it is not a zip this can read (encrypted, zip64, damaged).
    bool list(std::vector<ZipFile>& out) const;
    // Unpacks one file in pieces. False if it is damaged, or when `write` says no: then what was
    // written is not to be used.
    bool unpack(const ZipFile& f, const Write& write) const;

private:
    uint64_t size_;
    Read read_;
};

}  // namespace ltnx
