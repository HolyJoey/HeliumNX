// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// The lock screen: the background of the home screen, blurred, or the artwork of the game that is
// open; a large clock, the date, battery and
// network. Any button, a tap or a swipe up opens the home screen. It protects nothing.
#pragma once

#include <nanovg.h>

#include "core/config.hpp"
#include "platform/platform.hpp"
#include "ui/anim.hpp"

namespace ltnx {

class LockScreen {
public:
    enum class Action { None, Redraw, Unlocked };

    // boot: the console was just turned on. The logo of the start then moves to the corner and stays.
    void open(bool motion, bool boot = false) {
        motion_ = motion;
        unlocking_ = touch_ = false;
        lift_.set(0);
        logo_ = boot, logoMoved_ = !boot || !motion;
        corner_.set(logoMoved_ ? 1.0f : 0.0f);
    }
    Action handle(const Input& in, uint64_t now);
    bool animating(uint64_t now) const { return unlocking_ || lift_.running(now) || corner_.running(now); }
    // How far the lock screen is pushed up, in pixels; the home screen shows below it.
    float lift(uint64_t now) const { return lift_.value(now); }
    // game: one is open, and its artwork is what setBackdropApp() got
    void draw(NVGcontext* vg, uint64_t now, int battery, const SystemStatus& sys, const AppSettings& settings, bool game);

private:
    Action unlock(uint64_t now);
    ui::Tween lift_;
    ui::Tween corner_;  // 0: the logo is in the middle, 1: in the corner
    bool logo_ = false, logoMoved_ = true;
    bool motion_ = true, unlocking_ = false, touch_ = false;
    float touchY0_ = 0;
};

}  // namespace ltnx
