// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// How long nobody touched anything. The main loop dims the screen, shows the lock screen and goes to sleep.
// Dimming is a dark layer over the picture: the brightness of the console is never changed.
#pragma once

#include <algorithm>
#include <cstdint>

#include "platform/platform.hpp"

namespace ltnx {

class Idle {
public:
    static constexpr uint64_t kFadeMs = 1200, kGapMs = 5000;
    static constexpr float kDim = 0.7f;  // how much darker

    // Call every time round the main loop. counts: false where nothing may happen by itself.
    // True: the screen is bright again.
    bool update(uint64_t now, bool counts) {
        const bool was = dimmed_;
        // Away for a while: a game, sleep or one of Nintendo's screens was in front.
        if (!counts || now - seen_ > kGapMs) restart(now);
        seen_ = now;
        return was && !dimmed_;
    }
    // What the user did. True: it only made a dim screen bright, and nothing else should happen.
    bool use(const Input& in, uint64_t now) {
        const bool touch = in.touching || in.touchBegan || in.touchEnded;
        const bool was = dimmed_;
        if (in.down || in.home || in.pinch || touch || in.redraw || in.woke) restart(now);
        if (was && touch) touch_ = true;
        if (touch_) {  // until that finger is gone
            if (in.touchEnded || !touch) touch_ = false;
            return touch;
        }
        return was && (in.down || in.home || in.pinch);
    }
    void restart(uint64_t now) { used_ = stage_ = now, dimmed_ = false; }
    uint64_t time(uint64_t now) const { return now - used_; }        // since the last use
    void nextStage(uint64_t now) { stage_ = now; }                   // the lock screen came; a dim screen stays dim
    uint64_t stageTime(uint64_t now) const { return now - stage_; }  // since that, or the last use

    void dim(uint64_t now) {
        if (!dimmed_) dimAt_ = now;
        dimmed_ = true;
    }
    bool dimmed() const { return dimmed_; }
    bool fading(uint64_t now) const { return dimmed_ && now - dimAt_ < kFadeMs; }
    float black(uint64_t now) const { return dimmed_ ? kDim * std::min(1.0f, float(now - dimAt_) / float(kFadeMs)) : 0; }

private:
    uint64_t used_ = 0, stage_ = 0, seen_ = 0, dimAt_ = 0;
    bool dimmed_ = false, touch_ = false;
};

}  // namespace ltnx
