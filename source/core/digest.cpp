// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/digest.hpp"

#include <array>
#include <bit>
#include <cstdint>
#include <cstring>
#include <algorithm>

#ifdef __SWITCH__
#include <switch.h>
#endif

#include "core/text.hpp"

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

constexpr std::array<uint32_t, 64> kMd5Round {
    0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501, 0x698098d8, 0x8b44f7af, 0xffff5bb1,
    0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821, 0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453,
    0xd8a1e681, 0xe7d3fbc8, 0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a, 0xfffa3942,
    0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70, 0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05,
    0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665, 0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d,
    0x85845dd1, 0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391};

void addMd5Block(std::array<uint32_t, 4>& h, const uint8_t* p) {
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
        s = {s[3], s[1] + std::rotl(s[0] + f + kMd5Round[i] + w, kShifts[i / 16][i % 4]), s[1], s[2]};
    }
    for (size_t i = 0; i < 4; ++i) h[i] += s[i];
}

// Cuts what comes in into blocks of 64 bytes, and closes with the length of it all.
class Blocks {
public:
    template <class Add>
    void add(const void* data, size_t size, Add block) {
        const auto* p = static_cast<const uint8_t*>(data);
        size_ += size;
        while (size > 0) {
            if (!left_ && size >= 64) {
                block(p);
                p += 64, size -= 64;
                continue;
            }
            const size_t n = std::min(size, 64 - left_);
            std::memcpy(rest_.data() + left_, p, n);
            left_ += n, p += n, size -= n;
            if (left_ == 64) block(rest_.data()), left_ = 0;
        }
    }
    template <class Add>
    void finish(bool bigEndian, Add block) const {
        std::array<uint8_t, 128> end {};
        std::memcpy(end.data(), rest_.data(), left_);
        end[left_] = 0x80;
        const size_t total = left_ < 56 ? 64 : 128;
        const uint64_t bits = size_ * 8;
        for (size_t i = 0; i < 8; ++i) end[bigEndian ? total - 1 - i : total - 8 + i] = uint8_t(bits >> (8 * i));
        block(end.data());
        if (total == 128) block(end.data() + 64);
    }

private:
    std::array<uint8_t, 64> rest_ {};
    size_t left_ = 0;
    uint64_t size_ = 0;
};

}  // namespace

#ifdef __SWITCH__
struct Sha256::State {
    Sha256Context c;
};
Sha256::Sha256() : state_(std::make_unique<State>()) { sha256ContextCreate(&state_->c); }
void Sha256::add(const void* data, size_t size) { sha256ContextUpdate(&state_->c, data, size); }
std::array<uint8_t, 32> Sha256::finish() const {
    Sha256Context c = state_->c;  // the console's own closes for good: of a copy, so that more can be added here too
    std::array<uint8_t, 32> out {};
    sha256ContextGetHash(&c, out.data());
    return out;
}
#else
struct Sha256::State {
    std::array<uint32_t, 8> h {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    Blocks blocks;
};
Sha256::Sha256() : state_(std::make_unique<State>()) {}
void Sha256::add(const void* data, size_t size) {
    state_->blocks.add(data, size, [this](const uint8_t* p) { addBlock(state_->h, p); });
}
std::array<uint8_t, 32> Sha256::finish() const {
    auto h = state_->h;
    state_->blocks.finish(true, [&](const uint8_t* p) { addBlock(h, p); });
    std::array<uint8_t, 32> out {};
    for (size_t i = 0; i < out.size(); ++i) out[i] = uint8_t(h[i / 4] >> (24 - 8 * (i % 4)));
    return out;
}
#endif
Sha256::~Sha256() = default;

struct Md5::State {
    std::array<uint32_t, 4> h {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476};
    Blocks blocks;
};
Md5::Md5() : state_(std::make_unique<State>()) {}
Md5::~Md5() = default;
void Md5::add(const void* data, size_t size) {
    state_->blocks.add(data, size, [this](const uint8_t* p) { addMd5Block(state_->h, p); });
}
std::array<uint8_t, 16> Md5::finish() const {
    auto h = state_->h;
    state_->blocks.finish(false, [&](const uint8_t* p) { addMd5Block(h, p); });
    std::array<uint8_t, 16> out {};
    for (size_t i = 0; i < out.size(); ++i) out[i] = uint8_t(h[i / 4] >> (8 * (i % 4)));
    return out;
}

namespace {
template <class Hash>
std::string hexOf(const void* data, size_t size) {
    Hash h;
    h.add(data, size);
    const auto sum = h.finish();
    return toHex(sum.data(), sum.size());
}
}  // namespace

std::string sha256Hex(const void* data, size_t size) { return hexOf<Sha256>(data, size); }
std::string md5Hex(const void* data, size_t size) { return hexOf<Md5>(data, size); }

}  // namespace ltnx
