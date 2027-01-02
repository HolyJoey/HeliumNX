// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "ui/banner.hpp"
#include "core/i18n.hpp"

#include <utility>

#include "ui/theme.hpp"

namespace ltnx::ui {
namespace {

constexpr uint64_t kShowMs = 15000, kTellMs = 7000;
constexpr uint64_t kSettleMs = 700;  // an A that was meant for a game does not open it
constexpr float kW = 640, kH = 84, kY = 18;

}  // namespace

void Banner::show(std::string title, std::string text, Symbol symbol, bool open, bool stay, bool motion, uint64_t now) {
    title_ = std::move(title), text_ = std::move(text);
    symbol_ = symbol, open_ = open, stay_ = stay;
    shown_ = true;
    touch_ = false;
    since_ = now;
    if (motion) drop_.animate(0, 1, now, 260);
    else drop_.set(1);
}

bool Banner::expired(uint64_t now) {
    if (!shown_ || touch_ || stay_ || now < since_ + (open_ ? kShowMs : kTellMs)) return false;
    shown_ = false;
    return true;
}

Banner::Result Banner::handle(const Input& in, uint64_t now) {
    if (!shown_) return Result::Pass;
    if (in.touchBegan) {
        touch_ = box_.has(in.tx, in.ty);
        if (!touch_ && open_) shown_ = false;
    }
    if (touch_) {
        if (!in.touchEnded) return Result::Taken;
        touch_ = shown_ = false;
        return open_ && box_.has(in.tx, in.ty) ? Result::Open : Result::Taken;
    }
    if (!open_) return Result::Pass;
    if (!in.down) return Result::Pass;
    const bool settled = now >= since_ + kSettleMs;
    if (!settled) return Result::Pass;
    shown_ = false;
    if (in.down & BtnA) return Result::Open;
    return (in.down & BtnB) ? Result::Taken : Result::Pass;
}

void Banner::draw(NVGcontext* vg, uint64_t now) {
    if (!shown_) return;
    const float y = kY - (1 - drop_.value(now)) * (kH + kY + 10);
    box_ = {640 - kW / 2, kY, kW, kH};
    fillRound(vg, box_.x, y, kW, kH, 22, theme::panel());
    drawSymbol(vg, symbol_, box_.x + 42, y + kH / 2, 30, theme::white());
    const float right = box_.x + kW - 22;
    float x = right;
    for (const auto& [glyph, label] : {std::pair("B", tr("Later")), std::pair("A", tr("Show"))}) {
        if (!open_) break;
        x -= textWidth(vg, label, 17, theme::kSemiBold) + 34;
        nvgBeginPath(vg);
        nvgCircle(vg, x + 13, y + kH / 2, 13);
        nvgFillColor(vg, theme::white());
        nvgFill(vg);
        ui::text(vg, x + 13, y + kH / 2, glyph, 15, theme::kBold, theme::ink(), NVG_ALIGN_CENTER);
        ui::text(vg, x + 34, y + kH / 2, label, 17, theme::kSemiBold, theme::white());
        x -= 20;
    }
    const float left = box_.x + 74;
    ui::text(vg, left, y + 31, title_, 20, theme::kBold, theme::white(), NVG_ALIGN_LEFT, x - left);
    ui::text(vg, left, y + 56, text_, 16, theme::kMedium, theme::muted(), NVG_ALIGN_LEFT, x - left);
}

}  // namespace ltnx::ui
