#include "screens/lock_screen.hpp"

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
    if (unlocking_) return lift_.running(now) ? Action::None : Action::Unlocked;
    if (in.touchBegan) {
        touch_ = true;
        touchY0_ = in.ty;
    }
    if (touch_ && (in.touching || in.touchEnded)) lift_.set(std::max(0.0f, touchY0_ - in.ty));
    if (touch_ && in.touchEnded) {
        touch_ = false;
        const float up = lift_.value(now), moved = touchY0_ - in.ty;
        if (up > 110 || (moved < 12 && moved > -12)) return unlock(now);  // a swipe up, or a tap
        lift_.animate(up, 0, now, 250);                                   // not far enough: drop back
        return Action::Redraw;
    }
    if (touch_) return Action::Redraw;
    if (in.down & ~uint32_t(BtnMinus)) return unlock(now);
    return in.redraw ? Action::Redraw : Action::None;
}

void LockScreen::draw(NVGcontext* vg, uint64_t now, int battery, const SystemStatus& sys, const AppSettings& settings) {
    nvgSave(vg);
    nvgTranslate(vg, 0, -lift_.value(now));
    ui::drawLockBackground(vg);
    // Shade the lower part so white text is readable on any picture.
    nvgBeginPath(vg);
    nvgRect(vg, 0, 360, 1280, 360);
    nvgFillPaint(vg, nvgLinearGradient(vg, 0, 360, 0, 720, nvgRGBAf(0, 0, 0, 0), nvgRGBAf(0, 0, 0, 0.45f)));
    nvgFill(vg);

    const std::time_t t = std::time(nullptr);
    std::tm tm {};
    localtime_r(&t, &tm);
    const ClockText clock = clockText(tm, settings, false);
    const std::string date = dayText(tm) + (settings.monthFirst ? ", " : " ") + dateText(tm, settings);

    nvgFillColor(vg, theme::white());
    nvgFontFace(vg, theme::kLight);
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
    nvgTextLetterSpacing(vg, -6);
    nvgFontSize(vg, 156);
    const float clockRight = nvgText(vg, 72, 478, clock.time.c_str(), nullptr);
    nvgTextLetterSpacing(vg, 0);
    nvgFontSize(vg, 48);
    if (!clock.suffix.empty()) nvgText(vg, clockRight + 22, 512, clock.suffix.c_str(), nullptr);
    nvgFontSize(vg, 42);
    nvgText(vg, 78, 583, date.c_str(), nullptr);

    // Status row.
    float x = 80;
    const float cy = 645;
    nvgFontFace(vg, theme::kRegular);
    nvgFontSize(vg, 20);
    if (battery >= 0) {
        const float level = float(std::clamp(battery, 0, 100)) / 100;
        nvgBeginPath(vg);
        nvgRect(vg, x + 1, cy - 7, 27, 14);
        nvgStrokeColor(vg, theme::white());
        nvgStrokeWidth(vg, 2);
        nvgStroke(vg);
        nvgBeginPath(vg);
        nvgRect(vg, x + 4, cy - 4, 21 * level, 8);
        nvgRect(vg, x + 30, cy - 3, 3, 6);
        nvgFillColor(vg, theme::white());
        nvgFill(vg);
        const std::string s = std::to_string(battery) + "%" + (sys.charging ? ", charging" : "");
        x = nvgText(vg, x + 44, cy, s.c_str(), nullptr) + 26;
    }
    if (sys.hasNet) {
        ui::drawSymbol(vg, ui::Symbol::Wifi, x + 13, cy, 26, theme::white(), 1.7f);
        nvgFillColor(vg, theme::white());
        nvgFontFace(vg, theme::kRegular);
        nvgFontSize(vg, 20);
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        nvgText(vg, x + 36, cy, sys.connected ? "Connected" : "Not connected", nullptr);
    }
    nvgSave(vg);
    nvgTranslate(vg, 0, cy - ui::kFooterCy);
    ui::drawHint(vg, 1280 - theme::kMarginRight, "A", "Unlock");
    nvgRestore(vg);
    nvgRestore(vg);
}

}  // namespace ltnx
