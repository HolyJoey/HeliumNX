// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/zip.hpp"

#include <zlib.h>

#include <algorithm>
#include <string_view>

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

bool Zip::list(std::vector<ZipFile>& out) const {
    constexpr size_t kEnd = 22, kMostComment = 0xffff, kMostList = 4 * size_t(1024) * 1024;
    out.clear();
    if (size_ < kEnd) return false;
    // The end record is the last thing in it, but for a comment of up to 64 KB.
    std::string tail(size_t(std::min<uint64_t>(size_, kEnd + kMostComment)), '\0');
    const uint64_t tailAt = size_ - tail.size();
    if (!read_(tailAt, tail.data(), tail.size())) return false;
    const size_t end = tail.rfind(std::string_view("PK\5\6", 4), tail.size() - kEnd);
    if (end == std::string::npos) return false;
    Reader e {std::string_view(tail).substr(end)};
    const uint32_t count = e.get(10, 2), listSize = e.get(12, 4), listAt = e.get(16, 4);
    if (listSize > kMostList || uint64_t(listAt) + listSize > tailAt + end) return false;
    std::string list(listSize, '\0');
    if (!read_(listAt, list.data(), list.size())) return false;
    Reader r {list};
    size_t at = 0;
    for (uint32_t i = 0; i < count; ++i) {
        if (r.get(at, 4) != 0x02014b50) return false;
        const uint32_t flags = r.get(at + 8, 2), nameLen = r.get(at + 28, 2);
        ZipFile f;
        f.method = int(r.get(at + 10, 2));
        f.crc = r.get(at + 16, 4), f.packed = r.get(at + 20, 4), f.size = r.get(at + 24, 4), f.at = r.get(at + 42, 4);
        const size_t next = at + 46 + nameLen + r.get(at + 30, 2) + r.get(at + 32, 2);
        if (!r.ok || next > list.size() || (flags & 1) || f.size == 0xffffffffU || f.packed == 0xffffffffU) return false;
        f.name = list.substr(at + 46, nameLen);
        if (!f.name.empty() && f.name.back() != '/') out.push_back(std::move(f));  // not the folders
        at = next;
    }
    return r.ok;
}

bool Zip::unpack(const ZipFile& f, const Write& write) const {
    constexpr size_t kPiece = 256 * size_t(1024);
    std::string head(30, '\0');
    if (uint64_t(f.at) + head.size() > size_ || !read_(f.at, head.data(), head.size())) return false;
    Reader r {head};
    if (r.get(0, 4) != 0x04034b50) return false;
    uint64_t at = uint64_t(f.at) + head.size() + r.get(26, 2) + r.get(28, 2);
    if (at > size_ || size_ - at < f.packed || (f.method == 0 ? f.packed != f.size : f.method != 8)) return false;

    std::vector<Bytef> in(kPiece), out(f.method == 8 ? kPiece : 0);
    uint32_t left = f.packed;
    uint64_t written = 0;
    uLong crc = 0;
    auto give = [&](const Bytef* data, size_t n) {
        written += n;
        crc = crc32(crc, data, uInt(n));
        return written <= f.size && (n == 0 || write(data, n));
    };
    auto next = [&](size_t& n) {
        n = std::min<size_t>(left, in.size());
        if (!read_(at, in.data(), n)) return false;
        at += n, left -= uint32_t(n);
        return true;
    };
    bool ok = true;
    if (f.method == 0) {
        for (size_t n = 0; ok && left > 0;) ok = next(n) && give(in.data(), n);
    } else {
        z_stream s {};
        if (inflateInit2(&s, -15) != Z_OK) return false;
        int state = Z_OK;
        while (ok && state != Z_STREAM_END) {
            size_t n = 0;
            if (s.avail_in == 0) {
                ok = left > 0 && next(n);  // nothing left: it ends too early
                if (!ok) break;
                s.next_in = in.data(), s.avail_in = uInt(n);
            }
            s.next_out = out.data(), s.avail_out = uInt(out.size());
            state = inflate(&s, Z_NO_FLUSH);
            // No room for more is no mistake: the rest comes in the next round.
            ok = (state == Z_OK || state == Z_STREAM_END || state == Z_BUF_ERROR) && give(out.data(), out.size() - s.avail_out);
        }
        inflateEnd(&s);
    }
    return ok && written == f.size && crc == f.crc;
}

}  // namespace ltnx
