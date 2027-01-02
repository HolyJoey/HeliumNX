// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "screens/lock_screen.hpp"
#include "core/i18n.hpp"

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <string>

#include "core/clock.hpp"
#include "ui/background.hpp"
#include "ui/chrome.hpp"
#include "ui/theme.hpp"
#include "ui/widgets.hpp"

namespace ltnx {

LockScreen::Action LockScreen::unlock(uint64_t now) {
    if (!motion_) return Action::Unlocked;
    unlocking_ = true;
    lift_.animate(lift_.value(now), 720, now, 450);
    return Action::Redraw;
}

LockScreen::Action LockScreen::handle(const Input& in, uint64_t now) {
    if (asleep_) return in.redraw ? Action::Redraw : Action::None;
    if (unlocking_) return lift_.running(now) ? Action::None : Action::Unlocked;
    if (in.touchBegan) {
        touch_ = true;
        touchY0_ = in.ty;
    }
    if (touch_ && (in.touching || in.touchEnded)) lift_.set(std::max(0.0f, touchY0_ - in.ty));
    if (touch_ && in.touchEnded) {
        touch_ = false;
        const float up = lift_.value(now), moved = touchY0_ - in.ty;
        if (up > 110 || (moved < 12 && moved > -12)) {  // a swipe up, or a tap
            return unlock(now);
        }
        lift_.animate(up, 0, now, 250);                                   // not far enough: drop back
        return Action::Redraw;
    }
    if (touch_) return Action::Redraw;
    // Not by a stick: it moves when someone picks up the console.
    if (in.cross || (in.down & ~uint32_t(BtnUp | BtnDown | BtnLeft | BtnRight))) {
        return unlock(now);
    }
    return in.redraw ? Action::Redraw : Action::None;
}

void LockScreen::draw(NVGcontext* vg, uint64_t now, int battery, const SystemStatus& sys, const AppSettings& settings, bool game, bool ready) {
    nvgSave(vg);
    nvgTranslate(vg, 0, -lift_.value(now));
    if (boot_) ui::drawStart(vg, true);
    else ui::drawBackdrop(vg, game ? ui::Behind::LockGame : ui::Behind::Lock, now);
    if (!boot_) {
        nvgBeginPath(vg);  // shade the lower part: white text is readable on any picture
        nvgRect(vg, 0, 260, 1280, 460);
        nvgFillPaint(vg, nvgLinearGradient(vg, 0, 260, 0, 720, theme::shade(0), theme::shade(0.85f)));
        nvgFill(vg);
    }
    if (asleep_) return nvgRestore(vg);

    const std::time_t t = std::time(nullptr);
    std::tm tm {};
    localtime_r(&t, &tm);
    const ClockText clock = clockText(tm, settings, false);
    const std::string date = dayText(tm) + (settings.monthFirst ? ", " : " ") + dateText(tm, settings);

    constexpr float kX = theme::kMargin;
    const float right = kX + ui::text(vg, kX - 6, 478, clock.time, 170, theme::kBold, theme::white());
    if (!clock.suffix.empty()) ui::text(vg, right + 12, 516, clock.suffix, 44, theme::kSemiBold, theme::white());
    ui::text(vg, kX, 584, date, 34, theme::kSemiBold, theme::white());

    float x = kX;
    if (battery >= 0) {
        ui::drawBattery(vg, x, ui::kFooterCy, battery, sys.charging);
        x += 44 + ui::text(vg, x + 44, ui::kFooterCy, std::to_string(battery) + "%" + (sys.charging ? tr(", charging") : ""), 18, theme::kMedium, theme::white()) + 28;
    }
    if (sys.hasNet) {
        ui::drawSymbol(vg, ui::Symbol::Wifi, x + 12, ui::kFooterCy, 24, theme::white());
        ui::text(vg, x + 34, ui::kFooterCy, sys.connected ? tr("Connected") : tr("Not connected"), 18, theme::kMedium, theme::white());
    }
    if (ready) ui::drawHint(vg, theme::kRight, "A", tr("Unlock"));
    nvgRestore(vg);
}

}  // namespace ltnx
