// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "screens/play_screen.hpp"

#include <algorithm>
#include <cmath>
#include <ctime>
#include <random>

#include "ui/background.hpp"
#include "ui/chrome.hpp"
#include "ui/theme.hpp"
#include "ui/widgets.hpp"

namespace ltnx {
namespace {

constexpr float kLeft = theme::kMargin, kPickW = 592, kPickH = 333, kPickY = 138;
constexpr float kListX = 712, kListW = theme::kRight - kListX, kListY = 138, kRowH = 62;
constexpr int kRows = 8;
constexpr float kButtonY = kPickY + kPickH + 104;
constexpr float kStartW = 150;

}  // namespace

void PlayScreen::open(std::vector<Entry> all, bool keep) {
    const std::string before = keep && pick_ >= 0 ? items_[size_t(pick_)].key : std::string();
    apps_.clear(), items_.clear(), list_.clear();
    minutes_ = 0;
    for (auto& e : all) {
        apps_.push_back(std::move(e.app));
        items_.push_back(std::move(e.item));
        minutes_ += items_.back().usage.minutes;
        if (items_.back().usage.minutes) list_.push_back(int(items_.size()) - 1);
    }
    std::stable_sort(list_.begin(), list_.end(), [&](int a, int b) { return items_[size_t(a)].usage.minutes > items_[size_t(b)].usage.minutes; });
    touch_ = false;
    pick_ = -1;
    for (size_t i = 0; i < items_.size(); ++i)
        if (!before.empty() && items_[i].key == before) pick_ = int(i);
    if (!keep) onList_ = false, sel_ = top_ = 0, shown_.clear();
    sel_ = std::clamp(sel_, 0, std::max(0, listed() - 1));
    top_ = std::clamp(top_, 0, std::max(0, listed() - kRows));
    if (list_.empty()) onList_ = false;
    if (pick_ < 0) another();
}

void PlayScreen::another() {
    static std::minstd_rand random {uint32_t(std::time(nullptr))};
    pick_ = pickGame(items_, uint64_t(std::time(nullptr)), uint32_t(random()), shown_);
}

const AppEntry* PlayScreen::selected() const {
    const int i = onList_ && !list_.empty() ? list_[size_t(sel_)] : pick_;
    return i < 0 ? nullptr : &apps_[size_t(i)];
}

PlayScreen::Action PlayScreen::handle(const Input& in) {
    if (in.down & BtnPlus) return Action::Exit;
    const int lastTop = std::max(0, listed() - kRows);
    if (in.touchBegan) touch_ = true, dragged_ = false, touchX0_ = in.tx, touchY0_ = in.ty, top0_ = top_;
    if (touch_) {
        const float dy = touchY0_ - in.ty;
        if (std::fabs(dy) > 14 || std::fabs(in.tx - touchX0_) > 14) dragged_ = true;
        if (dragged_ && touchX0_ >= kListX) top_ = std::clamp(top0_ + int(std::lround(dy / kRowH)), 0, lastTop);
        if (!in.touchEnded) return dragged_ ? Action::Redraw : Action::None;
        touch_ = false;
        if (dragged_) return Action::Redraw;
        const ui::Rect start {kLeft, kButtonY, kStartW, ui::kPillH}, other {kLeft + kStartW + 14, kButtonY, 190, ui::kPillH}, card {kLeft, kPickY, kPickW, kPickH};
        if (pick_ >= 0 && (start.has(in.tx, in.ty) || other.has(in.tx, in.ty) || card.has(in.tx, in.ty))) {
            onList_ = false;
            if (start.has(in.tx, in.ty)) return Action::Start;
            if (card.has(in.tx, in.ty)) return Action::Details;
            another();
            return Action::Redraw;
        }
        const int row = in.ty < kListY ? -1 : int((in.ty - kListY) / kRowH);
        if (in.tx >= kListX && row >= 0 && row < kRows && top_ + row < listed()) {
            onList_ = true, sel_ = top_ + row;
            return Action::Details;
        }
        return Action::Redraw;
    }
    if (in.down & BtnB) return Action::Back;
    if ((in.down & BtnY) && pick_ >= 0) {
        onList_ = false;
        another();
        return Action::Redraw;
    }
    if ((in.down & BtnX) && selected()) return Action::Details;
    if ((in.down & BtnA) && selected()) return onList_ ? Action::Details : Action::Start;
    if ((in.down & BtnRight) && !onList_ && !list_.empty()) onList_ = true;
    else if ((in.down & BtnLeft) && onList_) onList_ = false;
    else if (onList_ && (in.down & (BtnUp | BtnDown))) {
        sel_ = std::clamp(sel_ + ((in.down & BtnDown) ? 1 : -1), 0, listed() - 1);
        top_ = std::clamp(top_, std::max(0, sel_ - kRows + 1), sel_);
    } else return in.redraw ? Action::Redraw : Action::None;
    return Action::Redraw;
}

void PlayScreen::drawPick(NVGcontext* vg) {
    ui::text(vg, kLeft, 112, "Pick for me", 22, theme::kSemiBold, theme::white());
    if (pick_ < 0) {
        ui::fillRound(vg, kLeft, kPickY, kPickW, kPickH, 18, theme::card());
        ui::text(vg, kLeft + kPickW / 2, kPickY + kPickH / 2, "There are no games to pick from yet.", 20, theme::kMedium, theme::white(), NVG_ALIGN_CENTER);
        return;
    }
    const AppEntry& e = apps_[size_t(pick_)];
    int image = 0;
    if (const std::string art = ui::artOf(p_, e, ArtKind::Hero); !art.empty()) {
        IconSource src;
        src.realPath = art;
        image = icons_.get("pick:" + art, src, int(kPickW), int(kPickH), Fit::Crop).image;
    }
    if (image) ui::fillImage(vg, image, kLeft, kPickY, kPickW, kPickH, 18);
    else {  // no artwork, or still loading: its icon
        ui::fillRound(vg, kLeft, kPickY, kPickW, kPickH, 18, theme::card());
        ui::drawIcon(vg, icons_, p_, e, kLeft + (kPickW - 180) / 2, kPickY + (kPickH - 180) / 2, 180, 26);
    }
    const float y = kPickY + kPickH + 18;
    ui::drawIcon(vg, icons_, p_, e, kLeft, y, 68, 12);
    ui::text(vg, kLeft + 84, y + 21, e.name, 26, theme::kBold, theme::white(), NVG_ALIGN_LEFT, kPickW - 84);
    ui::text(vg, kLeft + 84, y + 52, pickReason(items_[size_t(pick_)].usage, uint64_t(std::time(nullptr))), 18, theme::kMedium, theme::muted(), NVG_ALIGN_LEFT, kPickW - 84);
    ui::pill(vg, kLeft, kButtonY, "Start", true, !onList_, kStartW);
    ui::pill(vg, kLeft + kStartW + 14, kButtonY, "Find another", false, false, 190);
}

void PlayScreen::drawList(NVGcontext* vg) {
    ui::text(vg, kListX, 112, "Most played", 22, theme::kSemiBold, theme::white());
    if (list_.empty()) {
        ui::text(vg, kListX, kListY + 24, "Nothing played yet.", 20, theme::kMedium, theme::muted());
        return;
    }
    ui::text(vg, theme::kRight, 112, hoursText(minutes_) + " in " + std::to_string(listed()) + (listed() == 1 ? " app" : " apps"), 18, theme::kMedium, theme::muted(), NVG_ALIGN_RIGHT);
    const float most = float(items_[size_t(list_[0])].usage.minutes);
    for (int row = 0; row < kRows && top_ + row < listed(); ++row) {
        const int i = list_[size_t(top_) + size_t(row)];
        const float y = kListY + float(row) * kRowH, h = kRowH - 8;
        const uint64_t minutes = items_[size_t(i)].usage.minutes;
        ui::fillRound(vg, kListX, y, kListW, h, 12, theme::card());
        ui::drawIcon(vg, icons_, p_, apps_[size_t(i)], kListX + 7, y + 7, h - 14, 8);
        ui::text(vg, kListX + 60, y + 19, apps_[size_t(i)].name, 17, theme::kSemiBold, theme::white(), NVG_ALIGN_LEFT, kListW - 160);
        ui::text(vg, theme::kRight - 16, y + 19, hoursText(minutes), 17, theme::kSemiBold, theme::white(), NVG_ALIGN_RIGHT);
        const float w = kListW - 76;
        ui::fillRound(vg, kListX + 60, y + 37, w, 6, 3, theme::white(0.16f));
        ui::fillRound(vg, kListX + 60, y + 37, std::max(6.0f, w * float(minutes) / most), 6, 3, theme::white(0.85f));
        if (onList_ && top_ + row == sel_) ui::focusRing(vg, kListX, y, kListW, h, 12);
    }
}

void PlayScreen::draw(NVGcontext* vg, uint64_t now) {
    ui::drawBackdrop(vg, ui::Behind::Page, now);
    ui::drawTitle(vg, "Play time", kLeft);
    drawPick(vg);
    drawList(vg);
    ui::drawHintLeft(vg, kLeft, "B", "Back");
    float right = theme::kRight;
    if (selected()) {
        right = ui::drawHint(vg, right, "A", onList_ ? "Options" : "Start");
        if (!onList_) right = ui::drawHint(vg, right, "X", "Options");
    }
    if (pick_ >= 0) ui::drawHint(vg, right, "Y", "Find another");
}

}  // namespace ltnx
