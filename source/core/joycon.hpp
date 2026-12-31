// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// One Joy-Con on its own is held sideways, with SL and SR on top. The console tells its buttons as if it is held
// upright: this turns them. Bits as in libnx's HidNpadButton.
#pragma once

#include <cstdint>

namespace ltnx::joycon {

constexpr uint64_t bit(int n) { return uint64_t(1) << n; }
constexpr uint64_t kA = bit(0), kB = bit(1), kX = bit(2), kY = bit(3), kStickL = bit(4), kStickR = bit(5), kL = bit(6), kR = bit(7), kZL = bit(8), kZR = bit(9), kPlus = bit(10), kMinus = bit(11), kLeft = bit(12),
                   kUp = bit(13), kRight = bit(14), kDown = bit(15), kLLeft = bit(16), kLUp = bit(17), kLRight = bit(18), kLDown = bit(19), kRLeft = bit(20), kRUp = bit(21), kRRight = bit(22), kRDown = bit(23),
                   kLeftSL = bit(24), kLeftSR = bit(25), kRightSL = bit(26), kRightSR = bit(27);

// SL and SR are L and R, as in games. What is left over gets the rest: the shoulder button ZL, the trigger ZR, + or -
// is always +, and pressing the stick is -.
constexpr uint64_t sideways(uint64_t k, bool left) {
    struct Turn {
        uint64_t from, to;
    };
    constexpr Turn kOfLeft[] = {{kLRight, kLUp}, {kLUp, kLLeft}, {kLLeft, kLDown}, {kLDown, kLRight}, {kRight, kX}, {kUp, kY}, {kLeft, kB}, {kDown, kA},
                                {kLeftSL, kL}, {kLeftSR, kR}, {kL, kZL}, {kZL, kZR}, {kMinus, kPlus}, {kStickL, kMinus}};
    constexpr Turn kOfRight[] = {{kRLeft, kLUp}, {kRUp, kLRight}, {kRRight, kLDown}, {kRDown, kLLeft}, {kY, kX}, {kX, kA}, {kA, kB}, {kB, kY},
                                 {kRightSL, kL}, {kRightSR, kR}, {kR, kZL}, {kZR, kZR}, {kPlus, kPlus}, {kStickR, kMinus}};
    uint64_t out = 0;
    for (const Turn& t : left ? kOfLeft : kOfRight)
        if (k & t.from) out |= t.to;
    return out;
}

}  // namespace ltnx::joycon
