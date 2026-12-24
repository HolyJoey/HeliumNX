// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/digest.hpp"

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <algorithm>

#ifdef __SWITCH__
#include <switch.h>
#endif

namespace ltnx {
namespace {

#ifndef __SWITCH__
constexpr std::array<uint32_t, 64> kRound {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be,
    0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa,
    0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85,
    0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3,
    0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f,
    0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

void addBlock(std::array<uint32_t, 8>& h, const uint8_t* p) {
    std::array<uint32_t, 64> w {};
    for (size_t i = 0; i < 16; ++i) w[i] = uint32_t(p[i * 4]) << 24 | uint32_t(p[i * 4 + 1]) << 16 | uint32_t(p[i * 4 + 2]) << 8 | p[i * 4 + 3];
    for (size_t i = 16; i < 64; ++i) {
        const uint32_t a = std::rotr(w[i - 15], 7) ^ std::rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
        const uint32_t b = std::rotr(w[i - 2], 17) ^ std::rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + a + w[i - 7] + b;
    }
    std::array<uint32_t, 8> s = h;
    for (size_t i = 0; i < 64; ++i) {
        const uint32_t e = std::rotr(s[4], 6) ^ std::rotr(s[4], 11) ^ std::rotr(s[4], 25);
        const uint32_t t1 = s[7] + e + ((s[4] & s[5]) ^ (~s[4] & s[6])) + kRound[i] + w[i];
        const uint32_t a = std::rotr(s[0], 2) ^ std::rotr(s[0], 13) ^ std::rotr(s[0], 22);
        const uint32_t t2 = a + ((s[0] & s[1]) ^ (s[0] & s[2]) ^ (s[1] & s[2]));
        s = {t1 + t2, s[0], s[1], s[2], s[3] + t1, s[4], s[5], s[6]};
    }
    for (size_t i = 0; i < 8; ++i) h[i] += s[i];
}
#endif

void addMd5Block(std::array<uint32_t, 4>& h, const uint8_t* p) {
    static const std::array<uint32_t, 64> kSines = [] {
        std::array<uint32_t, 64> k {};
        for (size_t i = 0; i < 64; ++i) k[i] = uint32_t(std::floor(std::fabs(std::sin(double(i + 1))) * 4294967296.0));
        return k;
    }();
    static constexpr int kShifts[4][4] = {{7, 12, 17, 22}, {5, 9, 14, 20}, {4, 11, 16, 23}, {6, 10, 15, 21}};
    std::array<uint32_t, 4> s = h;
    for (size_t i = 0; i < 64; ++i) {
        uint32_t f = 0;
        size_t g = 0;
        switch (i / 16) {
            case 0: f = (s[1] & s[2]) | (~s[1] & s[3]), g = i; break;
            case 1: f = (s[3] & s[1]) | (~s[3] & s[2]), g = (5 * i + 1) % 16; break;
            case 2: f = s[1] ^ s[2] ^ s[3], g = (3 * i + 5) % 16; break;
            default: f = s[2] ^ (s[1] | ~s[3]), g = 7 * i % 16; break;
        }
        const uint32_t w = uint32_t(p[g * 4]) | uint32_t(p[g * 4 + 1]) << 8 | uint32_t(p[g * 4 + 2]) << 16 | uint32_t(p[g * 4 + 3]) << 24;
        s = {s[3], s[1] + std::rotl(s[0] + f + kSines[i] + w, kShifts[i / 16][i % 4]), s[1], s[2]};
    }
    for (size_t i = 0; i < 4; ++i) h[i] += s[i];
}

// What is left after the last whole block, then the length of it all.
template <class Add>
void addEnd(const uint8_t* rest, size_t left, uint64_t size, bool bigEndian, Add add) {
    std::array<uint8_t, 128> end {};
    if (left) std::memcpy(end.data(), rest, left);
    end[left] = 0x80;
    const size_t total = left < 56 ? 64 : 128;
    const uint64_t bits = size * 8;
    for (size_t i = 0; i < 8; ++i) end[bigEndian ? total - 1 - i : total - 8 + i] = uint8_t(bits >> (8 * i));
    add(end.data());
    if (total == 128) add(end.data() + 64);
}

constexpr char kHex[] = "0123456789abcdef";

}  // namespace

#ifdef __SWITCH__
struct Sha256::State {
    Sha256Context c;
};
Sha256::Sha256() : state_(std::make_unique<State>()) { sha256ContextCreate(&state_->c); }
void Sha256::add(const void* data, size_t size) { sha256ContextUpdate(&state_->c, data, size); }
std::array<uint8_t, 32> Sha256::finish() {
    std::array<uint8_t, 32> out {};
    sha256ContextGetHash(&state_->c, out.data());
    return out;
}
#else
struct Sha256::State {
    std::array<uint32_t, 8> h {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    std::array<uint8_t, 64> rest {};
    size_t left = 0;
    uint64_t size = 0;
};
Sha256::Sha256() : state_(std::make_unique<State>()) {}
void Sha256::add(const void* data, size_t size) {
    State& s = *state_;
    const auto* p = static_cast<const uint8_t*>(data);
    s.size += size;
    while (size > 0) {
        if (!s.left && size >= 64) {
            addBlock(s.h, p);
            p += 64, size -= 64;
            continue;
        }
        const size_t n = std::min(size, 64 - s.left);
        std::memcpy(s.rest.data() + s.left, p, n);
        s.left += n, p += n, size -= n;
        if (s.left == 64) addBlock(s.h, s.rest.data()), s.left = 0;
    }
}
std::array<uint8_t, 32> Sha256::finish() {
    State& s = *state_;
    addEnd(s.rest.data(), s.left, s.size, true, [&](const uint8_t* p) { addBlock(s.h, p); });
    std::array<uint8_t, 32> out {};
    for (size_t i = 0; i < out.size(); ++i) out[i] = uint8_t(s.h[i / 4] >> (24 - 8 * (i % 4)));
    return out;
}
#endif
Sha256::~Sha256() = default;

std::string sha256Hex(const void* data, size_t size) {
    Sha256 h;
    h.add(data, size);
    std::string out;
    for (const uint8_t b : h.finish()) out += kHex[b >> 4], out += kHex[b & 15];
    return out;
}

std::string md5Hex(const void* data, size_t size) {
    std::array<uint32_t, 4> h {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476};
    const auto* p = static_cast<const uint8_t*>(data);
    size_t left = size;
    for (; left >= 64; left -= 64, p += 64) addMd5Block(h, p);
    addEnd(p, left, size, false, [&](const uint8_t* block) { addMd5Block(h, block); });
    std::string out;
    for (const uint32_t v : h)
        for (int byte = 0; byte < 4; ++byte) out += {kHex[v >> (8 * byte + 4) & 15], kHex[v >> (8 * byte) & 15]};
    return out;
}

}  // namespace ltnx
