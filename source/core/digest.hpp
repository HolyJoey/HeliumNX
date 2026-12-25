// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Checksums of downloads: GitHub gives SHA-256, the HB App Store MD5.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

namespace ltnx {

// SHA-256 of something that comes in pieces. On the Switch the processor does it.
class Sha256 {
public:
    Sha256();
    ~Sha256();
    Sha256(const Sha256&) = delete;
    Sha256& operator=(const Sha256&) = delete;
    void add(const void* data, size_t size);
    std::array<uint8_t, 32> finish() const;  // of all that came so far

private:
    struct State;
    std::unique_ptr<State> state_;
};

// MD5 of something that comes in pieces.
class Md5 {
public:
    Md5();
    ~Md5();
    Md5(const Md5&) = delete;
    Md5& operator=(const Md5&) = delete;
    void add(const void* data, size_t size);
    std::array<uint8_t, 16> finish() const;

private:
    struct State;
    std::unique_ptr<State> state_;
};

std::string sha256Hex(const void* data, size_t size);  // 64 lowercase digits
std::string md5Hex(const void* data, size_t size);     // 32

}  // namespace ltnx
