// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// The lock screen: the background of the home screen, blurred, or the artwork of the game that is
// open, or what was picked for it; a large clock, the date, battery and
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

    // boot: the first one after a restart. Our own background with the logo, there at once and the same
    // until it is unlocked; artwork would only come in a moment later.
    void open(bool motion, bool boot = false) {
        boot_ = boot;
        motion_ = motion;
        unlocking_ = touch_ = asleep_ = false;
        lift_.set(0);
    }
    // It comes down over the page by itself, when nobody uses the console.
    void comeDown(uint64_t now) {
        if (motion_) lift_.animate(720, 0, now, 450);
    }
    // While the console sleeps only the picture shows, so it never wakes up with an old time.
    void setAsleep(bool asleep) { asleep_ = asleep; }
    bool asleep() const { return asleep_; }
    bool boot() const { return boot_; }
    bool unlocking() const { return unlocking_; }
    Action handle(const Input& in, uint64_t now);
    bool animating(uint64_t now) const { return unlocking_ || lift_.running(now); }
    // How far the lock screen is pushed up, in pixels; the home screen shows below it.
    float lift(uint64_t now) const { return lift_.value(now); }
    // game: one is open, and its artwork is what setBackdropApp() got. ready: buttons work already
    void draw(NVGcontext* vg, uint64_t now, int battery, const SystemStatus& sys, const AppSettings& settings, bool game, bool ready = true);

private:
    Action unlock(uint64_t now);
    ui::Tween lift_;
    bool motion_ = true, unlocking_ = false, touch_ = false, asleep_ = false, boot_ = false;
    float touchY0_ = 0;
};

}  // namespace ltnx
