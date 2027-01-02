// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "screens/tour_screen.hpp"
#include "core/i18n.hpp"

#include <algorithm>
#include <string>

#include "ui/background.hpp"
#include "ui/chrome.hpp"
#include "ui/theme.hpp"

namespace ltnx {
namespace {

struct Tip {
    const char *title, *text;
};

Tip tipOf(TourScreen::Step step) {
    using S = TourScreen::Step;
    switch (step) {
        case S::Games: return {tr("Your games"), tr("Move to choose one. A starts it, X shows its options.")};
        case S::Launch: return {tr("No forwarders needed"), tr("Does a game port need a forwarder? You can use this instead. Press X on it and open Launch options.")};
        case S::Tabs: return {tr("Tabs"), tr("ZL and ZR switch between your games and your homebrew. You can also make tabs of your own.")};
        case S::Find: return {tr("Find and arrange"), tr("Y shows all your apps, with search. Minus lets you move apps, remove them or put them in groups.")};
        case S::Quick: return {tr("Quick settings"), tr("Press R for brightness, volume, Wi-Fi and controllers. You can also move files to and from your PC, install games, or skip a song.")};
        default: return {tr("Make it yours"), tr("Press + on the home screen for the settings: there you change the style, the background, sounds and more.")};
    }
}

constexpr float kTipW = 486, kPad = 28, kGap = 16, kEdge = 24;

// Below what is lit, else above it, else beside it. In its lower right corner when there is no room.
ui::Rect placeTip(const ui::Rect& lit, float h) {
    const float x = std::clamp(lit.x, kEdge, 1280 - kEdge - kTipW), y = std::clamp(lit.y + 40, kEdge, 720 - kEdge - h);
    if (lit.w <= 0) return {(1280 - kTipW) / 2, (720 - h) / 2, kTipW, h};
    if (lit.y + lit.h + kGap + h <= 720 - kEdge) return {x, lit.y + lit.h + kGap, kTipW, h};
    if (lit.y - kGap - h >= kEdge) return {x, lit.y - kGap - h, kTipW, h};
    if (lit.x - kGap - kTipW >= kEdge) return {lit.x - kGap - kTipW, y, kTipW, h};
    if (lit.x + lit.w + kGap + kTipW <= 1280 - kEdge) return {lit.x + lit.w + kGap, y, kTipW, h};
    return {lit.x + lit.w - kGap - kTipW, lit.y + lit.h - kGap - h, kTipW, h};
}

}  // namespace

void TourScreen::open(bool hasApps, bool hello) {
    hasApps_ = hasApps;
    start_ = step_ = hello ? Step::Hello : Step::Games, drawn_ = Step::End;
    shown_ = {};
}

void TourScreen::go(int by) {
    step_ = Step(std::clamp(int(step_) + by, 0, int(Step::End)));
    if (step_ == Step::Launch && !hasApps_) step_ = Step(int(step_) + by);
}

TourScreen::Action TourScreen::handle(const Input& in) {
    if (step_ == Step::End) return in.down & BtnA ? Action::Done : in.redraw ? Action::Redraw : Action::None;
    if (step_ == Step::Hello && (in.down & (BtnB | BtnX))) return Action::Skipped;
    if (in.down & BtnX) step_ = Step::End;
    else if (in.down & BtnA) go(1);
    else if ((in.down & BtnB) && step_ != start_) go(-1);
    else return in.redraw ? Action::Redraw : Action::None;
    return Action::Moved;
}

void TourScreen::draw(NVGcontext* vg, uint64_t now, const ui::Rect& lit, bool motion) {
    if (step_ == Step::Hello) return ui::drawWelcome(vg, music_);
    if (step_ == Step::End) {
        ui::drawHello(vg, tr("Hope you like it!"), tr("Want to see this again? You can find the tour in Settings, under Launcher."), {{"A", tr("Start")}});
        return;
    }
    if (drawn_ != step_) {
        drawn_ = step_;
        from_ = shown_;
        if (motion && from_.w > 0 && lit.w > 0) glide_.animate(0, 1, now, 320);
        else glide_.set(1);
    }
    const float t = glide_.value(now);
    const auto mix = [t](float a, float b) { return a + (b - a) * t; };
    shown_ = {mix(from_.x, lit.x), mix(from_.y, lit.y), mix(from_.w, lit.w), mix(from_.h, lit.h)};

    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, 1280, 720);
    if (shown_.w > 0) {
        nvgRoundedRect(vg, shown_.x, shown_.y, shown_.w, shown_.h, 18);
        nvgPathWinding(vg, NVG_HOLE);
    }
    nvgFillColor(vg, theme::shade(0.72f));
    nvgFill(vg);
    if (shown_.w > 0) {
        nvgBeginPath(vg);
        nvgRoundedRect(vg, shown_.x, shown_.y, shown_.w, shown_.h, 18);
        nvgStrokeWidth(vg, 3.5f);
        nvgStrokeColor(vg, theme::white());
        nvgStroke(vg);
    }
    drawTip(vg, lit);
}

void TourScreen::drawTip(NVGcontext* vg, const ui::Rect& lit) const {
    const Tip tip = tipOf(step_);
    const float textH = ui::textBox(vg, 0, 0, kTipW - 2 * kPad, tip.text, 20, theme::muted(), false);
    const ui::Rect r = placeTip(lit, 74 + textH + 70);
    ui::fillRound(vg, r.x, r.y, r.w, r.h, 20, theme::panel());
    ui::text(vg, r.x + kPad, r.y + 42, tip.title, 28, theme::kBold, theme::white());
    ui::textBox(vg, r.x + kPad, r.y + 70, r.w - 2 * kPad, tip.text, 20, theme::muted(), true);
    const float cy = r.y + r.h - 34;
    const int skipped = !hasApps_ && step_ > Step::Launch ? 1 : 0, all = int(Step::End) - (hasApps_ ? 1 : 2);
    ui::text(vg, r.x + r.w - kPad, r.y + 42, std::to_string(int(step_) - skipped) + tr(" of ") + std::to_string(all), 18, theme::kMedium, theme::muted(), NVG_ALIGN_RIGHT);
    float right = ui::drawHintAt(vg, r.x + r.w - kPad, cy, "X", tr("Skip"));
    if (musicKey()) right = ui::drawHintAt(vg, right, cy, "Y", ui::musicHint(music_));
    if (step_ != start_) right = ui::drawHintAt(vg, right, cy, "B", tr("Back"));
    ui::drawHintAt(vg, right, cy, "A", tr("Next"));
}

}  // namespace ltnx
