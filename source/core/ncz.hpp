// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Turns a compressed part of a package (NCZ, inside an NSZ) back into what it was made from, while it comes
// in. The file itself says how; the result has to have the checksum of the original. The format is that of
// nsz by nicoboss, see CREDITS.md.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace ltnx::nsp {

class Ncz {
public:
    // begin: how large the original is, once. out: the next piece of it. Both give false to stop.
    Ncz(std::function<bool(uint64_t size)> begin, std::function<bool(const uint8_t* data, size_t size)> out);
    ~Ncz();
    Ncz(const Ncz&) = delete;
    Ncz& operator=(const Ncz&) = delete;
    // False: damaged (error is set), or begin or out said so (error is as it was).
    bool add(const uint8_t* data, size_t size, std::string& error);
    bool finish(std::string& error);

private:
    struct State;
    std::unique_ptr<State> s_;
};

// AES-128 in counter mode, both ways the same. at: where in the stream data starts.
void aesCtr(const uint8_t key[16], const uint8_t counter[16], uint64_t at, uint8_t* data, size_t size);

}  // namespace ltnx::nsp
