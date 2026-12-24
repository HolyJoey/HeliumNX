// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Made-up packages for the tests. Their parts are noise, with the description in the open.
#pragma once

#include <zstd.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "core/nsp.hpp"

namespace fake {

using Bytes = std::vector<uint8_t>;
using Files = std::vector<std::pair<std::string, Bytes>>;

inline void put(Bytes& b, uint64_t v, int n) {
    for (int i = 0; i < n; ++i) b.push_back(uint8_t(v >> (8 * i)));
}
inline Bytes noise(size_t n, uint32_t seed) {
    Bytes b(n);
    for (uint8_t& c : b) c = uint8_t((seed = seed * 1103515245 + 12345) >> 16 & 63);
    return b;
}
inline std::array<uint8_t, 32> hash(const Bytes& b) {
    ltnx::Sha256 h;
    h.add(b.data(), b.size());
    return h.finish();
}
inline ltnx::nsp::ContentId idOf(const Bytes& b) {
    ltnx::nsp::ContentId id {};
    std::copy_n(hash(b).begin(), 16, id.begin());
    return id;
}
inline std::string nameOf(const Bytes& b, const char* end = ".nca") { return ltnx::nsp::toHex(idOf(b)) + end; }

inline Bytes meta(uint64_t id, uint32_t version, uint8_t type, const std::vector<std::pair<Bytes, uint8_t>>& parts, uint32_t needs = 0) {
    Bytes b;
    put(b, id, 8), put(b, version, 4), put(b, type, 1), put(b, 0, 1), put(b, 16, 2), put(b, parts.size(), 2), put(b, 0, 2);
    b.resize(32);
    put(b, id ^ 0x800, 8), put(b, needs, 4), put(b, 0, 4);
    for (const auto& [data, kind] : parts) {
        const auto h = hash(data);
        b.insert(b.end(), h.begin(), h.end());
        b.insert(b.end(), h.begin(), h.begin() + 16);
        put(b, data.size(), 5), put(b, 0, 1), put(b, kind, 1), put(b, 0, 1);
    }
    b.resize(b.size() + 32);
    return b;
}
inline Bytes package(const Files& files, size_t gap = 0) {
    Bytes b {'P', 'F', 'S', '0'}, names, data;
    for (const auto& [name, d] : files) names.insert(names.end(), name.begin(), name.end()), names.push_back(0);
    while (names.size() % 32) names.push_back(0);
    put(b, files.size(), 4), put(b, names.size(), 4), put(b, 0, 4);
    size_t at = 0;
    for (const auto& [name, d] : files) {
        put(b, data.size(), 8), put(b, d.size(), 8), put(b, at, 4), put(b, 0, 4);
        at += name.size() + 1;
        data.insert(data.end(), d.begin(), d.end());
        data.resize(data.size() + gap);
    }
    b.insert(b.end(), names.begin(), names.end());
    b.insert(b.end(), data.begin(), data.end());
    return b;
}
// blockPower 0: all in one.
inline Bytes compress(const Bytes& original, int blockPower) {
    constexpr size_t kPlain = 0x4000;
    const size_t half = (original.size() - kPlain) / 2 / 16 * 16 + kPlain;
    Bytes key(16), counter(16), open = original, out(original.begin(), original.begin() + kPlain);
    for (size_t i = 0; i < 16; ++i) key[i] = uint8_t(i * 3 + 1), counter[i] = uint8_t(i < 8 ? i + 40 : 0);
    ltnx::nsp::aesCtr(key.data(), counter.data(), half, open.data() + half, open.size() - half);
    for (const char c : std::string("NCZSECTN")) out.push_back(uint8_t(c));
    put(out, 2, 8);
    for (const auto& [from, size, kind] : {std::tuple {kPlain, half - kPlain, 1}, std::tuple {half, original.size() - half, 3}}) {
        put(out, from, 8), put(out, size, 8), put(out, uint64_t(kind), 8), put(out, 0, 8);
        out.insert(out.end(), key.begin(), key.end()), out.insert(out.end(), counter.begin(), counter.end());
    }
    auto pack = [](const uint8_t* d, size_t n) {
        Bytes z(ZSTD_compressBound(n));
        z.resize(ZSTD_compress(z.data(), z.size(), d, n, 3));
        return z;
    };
    if (!blockPower) {
        const Bytes z = pack(open.data() + kPlain, open.size() - kPlain);
        out.insert(out.end(), z.begin(), z.end());
        return out;
    }
    const size_t size = size_t(1) << blockPower, all = open.size() - kPlain;
    Bytes sizes, data;
    uint32_t n = 0;
    for (size_t at = 0; at < all; at += size, ++n) {
        const uint8_t* d = open.data() + kPlain + at;
        const size_t k = std::min(size, all - at);
        Bytes z = pack(d, k);
        if (z.size() >= k || n == 1) z.assign(d, d + k);  // one is always as it was
        put(sizes, z.size(), 4);
        data.insert(data.end(), z.begin(), z.end());
    }
    for (const char c : std::string("NCZBLOCK")) out.push_back(uint8_t(c));
    put(out, 2, 1), put(out, 1, 1), put(out, 0, 1), put(out, uint64_t(blockPower), 1), put(out, n, 4), put(out, all, 8);
    out.insert(out.end(), sizes.begin(), sizes.end()), out.insert(out.end(), data.begin(), data.end());
    return out;
}

// A game with two parts, and one that only the eShop uses.
struct Game {
    Bytes a, b, cnmt;
    explicit Game(size_t size = 40000, uint32_t seed = 1, uint64_t id = 0x0100000000010000, uint8_t type = 0x80, uint32_t needs = 0)
        : a(noise(size, seed)), b(noise(size / 3 + 7, seed + 9)), cnmt(meta(id, 65536, type, {{a, 1}, {b, 3}, {noise(50, 5), 6}}, needs)) {}
    Files files() const { return {{nameOf(a), a}, {nameOf(b), b}, {nameOf(cnmt, ".cnmt.nca"), cnmt}, {"0100.tik", Bytes(700, 1)}, {"0100.cert", Bytes(1000, 2)}, {"info.xml", Bytes(100, 'x')}}; }
};

}  // namespace fake
