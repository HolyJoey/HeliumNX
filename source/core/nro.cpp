// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/nro.hpp"

#include <cstdio>
#include <cstring>
#include <string>

namespace ltnx {
namespace {

constexpr uint64_t kHeaderOffset = 0x10;
constexpr uint64_t kHeaderEnd = 0x80;  // NroStart (0x10) + NroHeader (0x70)
constexpr uint64_t kNacpSize = 0x4000;
constexpr uint64_t kNacpLangEntries = 16;
constexpr uint64_t kNacpNameLen = 0x200;
constexpr uint64_t kNacpAuthorLen = 0x100;
constexpr uint64_t kNacpVersionOffset = 0x3060;
constexpr uint64_t kNacpVersionLen = 0x10;
constexpr uint64_t kMaxIconSize = 0x20000;  // the system's own limit for an icon

struct Section {
    uint64_t offset, size;
};

uint32_t le32(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }
uint64_t le64(const uint8_t* p) { return uint64_t(le32(p)) | uint64_t(le32(p + 4)) << 32; }

// Section lies fully inside [base, fileSize), without overflow.
bool sectionInside(const Section& s, uint64_t base, uint64_t fileSize) {
    if (base > fileSize) return false;
    uint64_t room = fileSize - base;
    return s.offset <= room && s.size <= room - s.offset;
}

}  // namespace

const char* nroStatusName(NroStatus s) {
    switch (s) {
        case NroStatus::Ok: return "ok";
        case NroStatus::NoAssets: return "no assets";
        case NroStatus::TooSmall: return "too small";
        case NroStatus::BadMagic: return "not an NRO";
        case NroStatus::BadHeader: return "bad header";
        case NroStatus::ReadError: return "read error";
    }
    return "?";
}

std::string cleanString(const char* s, size_t maxLen) {
    size_t n = strnlen(s, maxLen);
    std::string out;
    out.reserve(n);
    const auto* p = reinterpret_cast<const unsigned char*>(s);
    for (size_t i = 0; i < n;) {
        unsigned char c = p[i];
        size_t len = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
        bool ok = len > 0 && i + len <= n;
        for (size_t k = 1; ok && k < len; ++k) ok = (p[i + k] & 0xC0) == 0x80;
        if (ok && len == 1 && c < 0x20) ok = false;  // control characters
        if (ok) {
            out.append(s + i, len);
            i += len;
        } else {
            out += '?';
            ++i;
        }
    }
    // Trim spaces at both ends.
    size_t a = out.find_first_not_of(' ');
    if (a == std::string::npos) return {};
    size_t b = out.find_last_not_of(' ');
    return out.substr(a, b - a + 1);
}

NroStatus parseNro(uint64_t fileSize, const ReadAt& read, NroMeta& out) {
    out = {};
    if (fileSize < kHeaderEnd) return NroStatus::TooSmall;

    uint8_t hdr[kHeaderEnd - kHeaderOffset];
    if (!read(kHeaderOffset, hdr, sizeof hdr)) return NroStatus::ReadError;
    if (std::memcmp(hdr, "NRO0", 4) != 0) return NroStatus::BadMagic;
    uint64_t codeSize = le32(hdr + 0x08);  // NroHeader.size, at file offset 0x18
    if (codeSize < kHeaderEnd || codeSize > fileSize) return NroStatus::BadHeader;

    // ASET header: magic, version, then icon, nacp, romfs as {u64 offset, u64 size}.
    const uint64_t aset = codeSize;
    if (fileSize - aset < 0x38) return NroStatus::NoAssets;
    uint8_t ah[0x38];
    if (!read(aset, ah, sizeof ah)) return NroStatus::ReadError;
    if (std::memcmp(ah, "ASET", 4) != 0) return NroStatus::NoAssets;
    Section icon {le64(ah + 0x08), le64(ah + 0x10)};
    Section nacp {le64(ah + 0x18), le64(ah + 0x20)};

    if (icon.size > 0 && icon.size <= kMaxIconSize && sectionInside(icon, aset, fileSize)) {
        out.iconOffset = aset + icon.offset;
        out.iconSize = icon.size;
    }

    if (nacp.size >= kNacpSize && sectionInside(nacp, aset, fileSize)) {
        // Only the parts we use: 16 name/author entries and the version string.
        static_assert(kNacpLangEntries * (kNacpNameLen + kNacpAuthorLen) <= kNacpVersionOffset);
        std::string entries(kNacpLangEntries * (kNacpNameLen + kNacpAuthorLen), '\0');  // 12 KB: heap, not stack
        char version[kNacpVersionLen];
        if (!read(aset + nacp.offset, entries.data(), entries.size()) ||
            !read(aset + nacp.offset + kNacpVersionOffset, version, sizeof version))
            return NroStatus::ReadError;
        // First language with a name, American English first (as most homebrew fills).
        for (uint64_t i = 0; i < kNacpLangEntries; ++i) {
            const char* e = entries.data() + i * (kNacpNameLen + kNacpAuthorLen);
            std::string name = cleanString(e, kNacpNameLen);
            if (name.empty()) continue;
            out.name = std::move(name);
            out.author = cleanString(e + kNacpNameLen, kNacpAuthorLen);
            break;
        }
        out.version = cleanString(version, kNacpVersionLen);
    }
    return NroStatus::Ok;
}

NroStatus parseNroFile(const std::string& realPath, NroMeta& out) {
    FILE* f = std::fopen(realPath.c_str(), "rb");
    if (!f) return NroStatus::ReadError;
    // A small buffer: we read a few hundred bytes from each file, not whole blocks.
    char buf[1024];
    std::setvbuf(f, buf, _IOFBF, sizeof buf);
    NroStatus st = NroStatus::ReadError;
    if (std::fseek(f, 0, SEEK_END) == 0) {
        long size = std::ftell(f);
        if (size >= 0) {
            st = parseNro(uint64_t(size), [f](uint64_t off, void* dst, size_t len) {
                return std::fseek(f, long(off), SEEK_SET) == 0 && std::fread(dst, 1, len, f) == len;
            }, out);
        }
    }
    std::fclose(f);
    return st;
}

}  // namespace ltnx
