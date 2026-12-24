// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "ui/styles.hpp"

#include "core/config.hpp"
#include "ui/icons.hpp"
#include "ui/theme.hpp"
#include "ui/widgets.hpp"

namespace ltnx::ui {

void drawStyleCard(NVGcontext* vg, int i, float left, float top, float scale, bool on, bool focused) {
    nvgSave(vg);
    nvgTranslate(vg, left, top);
    nvgScale(vg, scale, scale);
    const float x = 0, y = 0;
    const bool soft = i == kArcade || i == kStage;
    nvgBeginPath(vg);
    nvgRoundedRect(vg, x, y, kStyleW, kStyleH, 14);
    nvgFillPaint(vg, nvgLinearGradient(vg, x, y + kStyleH, x + kStyleW, y, soft ? nvgRGB(0x1d, 0x24, 0x38) : nvgRGB(0x10, 0x16, 0x26), soft ? nvgRGB(0x34, 0x40, 0x5e) : nvgRGB(0x5a, 0x7f, 0xb8)));
    nvgFill(vg);
    auto box = [&](float bx, float by, float w, float h, float r, float a) { ui::fillRound(vg, x + bx, y + by, w, h, r, theme::white(a)); };
    if (i == kCinema) {
        box(12, 26, 62, 14, 4, 0.9f), box(12, 48, 28, 9, 4.5f, 0.9f), box(44, 48, 28, 9, 4.5f, 0.35f);
        box(12, 70, 24, 34, 3, 0.95f);
        for (int k = 0; k < 6; ++k) box(40 + float(k) * 24, 75, 20, 29, 3, 0.4f);
    } else if (i == kSkyline) {
        box(12, 14, 20, 20, 5, 0.95f);
        for (int k = 0; k < 7; ++k) box(37 + float(k) * 20, 17, 15, 15, 4, 0.4f);
        box(12, 48, 62, 14, 4, 0.9f), box(12, 68, 28, 8, 4, 0.9f);
        for (int k = 0; k < 4; ++k) box(12 + float(k) * 45, 86, 41, 18, 4, 0.25f);
    } else if (i == kArcade) {
        for (int k = 0; k < 5; ++k) box(8, 22 + float(k) * 15, 9, 9, 3, k == 1 ? 0.95f : 0.4f);
        for (int k = 0; k < 12; ++k) box(28 + float(k % 6) * 28, 16 + ui::rowOf(size_t(k), 6) * 46, 24, 38, 3, k == 0 ? 0.95f : 0.4f);
    } else {
        nvgSave(vg);
        nvgIntersectScissor(vg, x, y, kStyleW, kStyleH);
        box(-60, 24, 80, 46, 5, 0.25f), box(kStyleW - 20, 24, 80, 46, 5, 0.25f);
        nvgRestore(vg);
        box(30, 18, 142, 60, 6, 0.6f), box(38, 60, 26, 9, 4.5f, 0.95f);
        for (int k = 0; k < 6; ++k) box(47 + float(k) * 19, 88, 13, 13, 4, 0.45f);
    }
    if (on) {
        ui::fillRound(vg, x + kStyleW - 32, y + 8, 24, 24, 12, theme::white());
        ui::drawSymbol(vg, ui::Symbol::Check, x + kStyleW - 20, y + 20, 16, theme::ink(), 2.6f);
    }
    ui::text(vg, x + kStyleW / 2, y + kStyleH + 22, homeStyles()[size_t(i)], 17, theme::kSemiBold, theme::white(on ? 1 : 0.72f), NVG_ALIGN_CENTER);
    nvgRestore(vg);
    if (focused) ui::focusRing(vg, left, top, kStyleW * scale, kStyleH * scale, 14 * scale);
}

}  // namespace ltnx::ui
