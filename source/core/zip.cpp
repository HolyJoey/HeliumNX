// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/zip.hpp"

#include <zlib.h>

namespace ltnx {
namespace {

// Little-endian numbers; `ok` turns false past the end.
struct Reader {
    std::string_view d;
    bool ok = true;
    uint32_t get(size_t at, int bytes) {
        if (at > d.size() || d.size() - at < size_t(bytes)) {
            ok = false;
            return 0;
        }
        uint32_t v = 0;
        for (int i = 0; i < bytes; ++i) v |= uint32_t(static_cast<unsigned char>(d[at + size_t(i)])) << (8 * i);
        return v;
    }
};

}  // namespace

bool listZip(std::string_view zip, std::vector<ZipFile>& out) {
    out.clear();
    if (zip.size() < 22) return false;
    // The end record is the last thing in it, but for a comment of up to 64 KB.
    const size_t end = zip.rfind(std::string_view("PK\5\6", 4), zip.size() - 22);
    if (end == std::string_view::npos || zip.size() - end > 22 + 0xffff) return false;
    Reader r {zip};
    const uint32_t count = r.get(end + 10, 2);
    size_t at = r.get(end + 16, 4);
    for (uint32_t i = 0; i < count; ++i) {
        if (r.get(at, 4) != 0x02014b50) return false;
        const uint32_t flags = r.get(at + 8, 2), nameLen = r.get(at + 28, 2);
        ZipFile f;
        f.method = int(r.get(at + 10, 2));
        f.crc = r.get(at + 16, 4), f.packed = r.get(at + 20, 4), f.size = r.get(at + 24, 4), f.at = r.get(at + 42, 4);
        const size_t next = at + 46 + nameLen + r.get(at + 30, 2) + r.get(at + 32, 2);
        if (!r.ok || next > zip.size() || (flags & 1) || f.size == 0xffffffffU || f.packed == 0xffffffffU) return false;
        f.name = zip.substr(at + 46, nameLen);
        if (!f.name.empty() && f.name.back() != '/') out.push_back(std::move(f));  // not the folders
        at = next;
    }
    return r.ok;
}

bool readZip(std::string_view zip, const ZipFile& f, std::string& out) {
    out.clear();
    Reader r {zip};
    if (r.get(f.at, 4) != 0x04034b50) return false;
    const size_t at = size_t(f.at) + 30 + r.get(size_t(f.at) + 26, 2) + r.get(size_t(f.at) + 28, 2);
    if (!r.ok || at > zip.size() || zip.size() - at < f.packed) return false;
    const std::string_view packed = zip.substr(at, f.packed);
    bool ok = false;
    if (f.method == 0 && f.packed == f.size) {
        out = packed;
        ok = true;
    } else if (f.method == 8 && f.size / 1100 <= f.packed) {  // deflate packs 1032 times at most
        out.resize(f.size);
        z_stream s {};
        s.next_in = const_cast<Bytef*>(reinterpret_cast<const Bytef*>(packed.data()));
        s.avail_in = uInt(packed.size());
        s.next_out = reinterpret_cast<Bytef*>(out.data());
        s.avail_out = uInt(out.size());
        if (inflateInit2(&s, -15) == Z_OK) {
            ok = inflate(&s, Z_FINISH) == Z_STREAM_END && s.total_out == f.size;
            inflateEnd(&s);
        }
    }
    ok = ok && crc32(0, reinterpret_cast<const Bytef*>(out.data()), uInt(out.size())) == f.crc;
    if (!ok) out.clear();
    return ok;
}

}  // namespace ltnx
