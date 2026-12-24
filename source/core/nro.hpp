// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// NRO header and ASET parser. Every size and offset in the file is untrusted.
//
// Layout: 0x10 NRO0 header (size of the code part at 0x18), then at that size
// the ASET header with icon / NACP / romfs sections, offsets relative to ASET.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

namespace ltnx {

struct NroMeta {
    std::string name;     // from the NACP, empty if the NRO has none
    std::string author;
    std::string version;
    uint64_t iconOffset = 0;  // absolute file offset of the JPEG icon, 0 if none
    uint64_t iconSize = 0;
};

enum class NroStatus {
    Ok,         // NRO with valid ASET (icon and NACP may still be missing)
    NoAssets,   // valid NRO, no ASET section: name comes from the file name
    TooSmall,
    BadMagic,
    BadHeader,  // code size outside the file
    ReadError,
};

const char* nroStatusName(NroStatus s);

// Reads len bytes at off into buf. False if it could not read them all.
using ReadAt = std::function<bool(uint64_t off, void* buf, size_t len)>;

NroStatus parseNro(uint64_t fileSize, const ReadAt& read, NroMeta& out);
NroStatus parseNroFile(const std::string& realPath, NroMeta& out);

// Cuts at the first NUL and replaces invalid UTF-8 with '?'.
std::string cleanString(const char* s, size_t maxLen);

}  // namespace ltnx
