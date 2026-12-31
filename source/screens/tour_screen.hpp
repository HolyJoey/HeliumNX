// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// The welcome tour: short tips over the real pages, with the part they are about lit up. The app draws the
// page below. After the first start, and from Settings > Launcher.
#pragma once

#include <nanovg.h>

#include <cstdint>

#include "platform/platform.hpp"
#include "ui/anim.hpp"
#include "ui/widgets.hpp"

namespace ltnx {

class TourScreen {
public:
    enum class Step { Hello, Games, Launch, Tabs, Find, Quick, Settings, End };
    enum class Action { None, Redraw, Moved, Done, Skipped };  // Moved: to another step(). Skipped: at the welcome already

    // hasApps: without apps there are no launch options to show. hello: with the welcome, which the first start already showed.
    void open(bool hasApps, bool hello);
    Step step() const { return step_; }
    bool musicKey() const { return step_ != Step::Find && step_ != Step::End; }  // Y is something else in the tip of Find
    void setMusic(bool on) { music_ = on; }  // for the label of Y, which the app does
    Action handle(const Input& in);
    bool animating(uint64_t now) const { return glide_.running(now); }
    // lit: what the tip is about, empty if it is not on the page.
    void draw(NVGcontext* vg, uint64_t now, const ui::Rect& lit, bool motion);

private:
    void go(int by);
    void drawTip(NVGcontext* vg, const ui::Rect& lit) const;

    Step start_ = Step::Games, step_ = Step::Games, drawn_ = Step::End;
    bool hasApps_ = true, music_ = false;
    ui::Tween glide_;  // 0-1: the light goes from one part to the next
    ui::Rect from_, shown_;
};

}  // namespace ltnx
