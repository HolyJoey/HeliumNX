// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "screens/play_screen.hpp"
#include "core/i18n.hpp"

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
constexpr float kPanelW = 400, kPanelX = 1280 - 20 - kPanelW;

}  // namespace

void PlayScreen::setPeople(std::vector<ConsoleUser> users, const std::string& current) {
    people_ = std::move(users);
    if (choice()) people_.push_back({"", tr("Everyone")});
    const auto it = std::find_if(people_.begin(), people_.end(), [&](const ConsoleUser& u) { return u.id == current; });
    person_ = it == people_.end() ? std::max(0, int(people_.size()) - 1) : int(it - people_.begin());
    onUser_ = choosing_ = resetting_ = false;
}

std::string PlayScreen::user() const { return choice() ? people_[size_t(person_)].id : std::string(); }
std::string PlayScreen::userName() const { return people_.empty() ? std::string() : people_[size_t(person_)].name; }

void PlayScreen::open(std::vector<Entry> all, bool keep, bool loading) {
    loading_ = loading;
    resetting_ = false;  // the list can change under the question
    const std::string before = keep && pick_ >= 0 ? items_[size_t(pick_)].key : std::string();
    const std::string row = keep && sel_ < listed() ? items_[size_t(list_[size_t(sel_)])].key : std::string();
    apps_.clear(), items_.clear(), list_.clear();
    minutes_ = 0;
    for (auto& e : all) {
        apps_.push_back(std::move(e.app));
        items_.push_back(std::move(e.item));
        minutes_ += items_.back().usage.minutes;
        if (items_.back().usage.minutes && !loading) list_.push_back(int(items_.size()) - 1);
    }
    std::stable_sort(list_.begin(), list_.end(), [&](int a, int b) { return items_[size_t(a)].usage.minutes > items_[size_t(b)].usage.minutes; });
    touch_ = false;
    pick_ = -1;
    for (size_t i = 0; i < items_.size(); ++i)
        if (!before.empty() && items_[i].key == before) pick_ = int(i);
    for (int i = 0; i < listed(); ++i)
        if (!row.empty() && items_[size_t(list_[size_t(i)])].key == row) sel_ = i;
    if (!keep) onList_ = false, sel_ = top_ = 0, shown_.clear();
    sel_ = std::clamp(sel_, 0, std::max(0, listed() - 1));
    top_ = std::clamp(top_, std::max(0, sel_ - kRows + 1), std::max(0, std::min(sel_, listed() - kRows)));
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

ui::Rect PlayScreen::row(int i) const { return {kPanelX + 26, 104 + float(i) * ui::kRowPitch, kPanelW - 52, 56}; }

PlayScreen::Action PlayScreen::pickUser(int i) {
    choosing_ = false;
    if (i == person_) return Action::Redraw;
    person_ = i;
    onList_ = false, sel_ = top_ = 0;
    return Action::SwitchUser;
}

PlayScreen::Action PlayScreen::handlePeople(const Input& in) {
    if (in.touchBegan) touch_ = true, touchX0_ = in.tx, touchY0_ = in.ty;
    if (touch_) {
        if (!in.touchEnded) return Action::None;
        touch_ = false;
        for (int i = 0; i < int(people_.size()); ++i)
            if (row(i).has(in.tx, in.ty) && row(i).has(touchX0_, touchY0_)) return pickUser(i);
        if (in.tx < kPanelX) choosing_ = false;
        return Action::Redraw;
    }
    if (in.down & BtnB) choosing_ = false;
    else if (in.down & BtnA) return pickUser(row_);
    else if (in.down & (BtnUp | BtnDown)) row_ = std::clamp(row_ + ((in.down & BtnDown) ? 1 : -1), 0, int(people_.size()) - 1);
    else return in.redraw ? Action::Redraw : Action::None;
    return Action::Redraw;
}

bool PlayScreen::canReset() const { return onList_ && !onUser_ && !loading_ && selected() && selected()->kind == AppEntry::Kind::Homebrew; }
ui::Rect PlayScreen::answer(int i) const { return {kPanelX + 26, 206 + float(i) * ui::kRowPitch, kPanelW - 52, 56}; }

PlayScreen::Action PlayScreen::answered(int i) {
    resetting_ = false;
    return i == 1 ? Action::Reset : Action::Redraw;
}

PlayScreen::Action PlayScreen::handleReset(const Input& in) {
    if (in.touchBegan) touch_ = true, touchX0_ = in.tx, touchY0_ = in.ty;
    if (touch_) {
        if (!in.touchEnded) return Action::None;
        touch_ = false;
        for (int i = 0; i < 2; ++i)
            if (answer(i).has(in.tx, in.ty) && answer(i).has(touchX0_, touchY0_)) return answered(i);
        if (in.tx < kPanelX) resetting_ = false;
        return Action::Redraw;
    }
    if (in.down & BtnB) return answered(0);
    if (in.down & BtnA) return answered(row_);
    if (!(in.down & (BtnUp | BtnDown))) return in.redraw ? Action::Redraw : Action::None;
    row_ = (in.down & BtnDown) ? 1 : 0;
    return Action::Redraw;
}

PlayScreen::Action PlayScreen::handle(const Input& in) {
    if (choosing_) return handlePeople(in);
    if (resetting_) return handleReset(in);
    const int lastTop = std::max(0, listed() - kRows);
    if (in.touchBegan) touch_ = true, dragged_ = false, touchX0_ = in.tx, touchY0_ = in.ty, top0_ = top_;
    if (touch_) {
        const float dy = touchY0_ - in.ty;
        if (std::fabs(dy) > 14 || std::fabs(in.tx - touchX0_) > 14) dragged_ = true;
        if (dragged_ && touchX0_ >= kListX) top_ = std::clamp(top0_ + int(std::lround(dy / kRowH)), 0, lastTop);
        if (!in.touchEnded) return dragged_ ? Action::Redraw : Action::None;
        touch_ = false;
        if (dragged_) return Action::Redraw;
        if (choice() && chip_.has(in.tx, in.ty)) {
            choosing_ = onUser_ = true, row_ = person_;
            return Action::Redraw;
        }
        onUser_ = false;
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
    if (onUser_ && (in.down & (BtnA | BtnDown | BtnLeft))) {
        if (in.down & BtnA) choosing_ = true, row_ = person_;
        else onUser_ = false;
        return Action::Redraw;
    }
    if (choice() && !onUser_ && (in.down & BtnUp) && (!onList_ || sel_ == 0)) {
        onUser_ = true;
        return Action::Redraw;
    }
    if ((in.down & BtnY) && pick_ >= 0) {
        onList_ = onUser_ = false;
        another();
        return Action::Redraw;
    }
    if (onUser_) return in.redraw ? Action::Redraw : Action::None;
    if ((in.down & BtnX) && canReset()) {
        resetting_ = true, row_ = 0;  // starts on "keep"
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
    ui::text(vg, kLeft, 112, tr("Pick for me"), 22, theme::kSemiBold, theme::white());
    if (pick_ < 0) {
        ui::fillRound(vg, kLeft, kPickY, kPickW, kPickH, 18, theme::card());
        ui::text(vg, kLeft + kPickW / 2, kPickY + kPickH / 2, tr("There are no games to pick from yet."), 20, theme::kMedium, theme::white(), NVG_ALIGN_CENTER);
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
    const PlayItem& item = items_[size_t(pick_)];
    const std::string why = loading_ ? std::string() : pickReason(item.usage, uint64_t(std::time(nullptr)), item.byOthers ? userName() : std::string());
    ui::text(vg, kLeft + 84, y + 52, why, 18, theme::kMedium, theme::muted(), NVG_ALIGN_LEFT, kPickW - 84);
    ui::pill(vg, kLeft, kButtonY, tr("Start"), true, !onList_ && !onUser_, kStartW);
    ui::pill(vg, kLeft + kStartW + 14, kButtonY, tr("Find another"), false, false, 190);
}

void PlayScreen::drawList(NVGcontext* vg) {
    ui::text(vg, kListX, 112, tr("Most played"), 22, theme::kSemiBold, theme::white());
    if (loading_ || list_.empty()) {
        ui::text(vg, kListX, kListY + 24, loading_ ? tr("Loading...") : tr("Nothing played yet."), 20, theme::kMedium, theme::muted());
        return;
    }
    ui::text(vg, theme::kRight, 112, hoursText(minutes_) + tr(" in ") + std::to_string(listed()) + (listed() == 1 ? tr(" app") : tr(" apps")), 18, theme::kMedium, theme::muted(), NVG_ALIGN_RIGHT);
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
        if (onList_ && !onUser_ && top_ + row == sel_) ui::focusRing(vg, kListX, y, kListW, h, 12);
    }
}

// As at the top of the home screen.
void PlayScreen::drawUser(NVGcontext* vg) {
    chip_ = {};
    if (people_.empty()) return;
    const std::string name = userName();
    const float w = std::min(240.0f, ui::textWidth(vg, name, 20, theme::kSemiBold)), x = theme::kRight - w - 56;
    nvgBeginPath(vg);
    nvgCircle(vg, x + 22, 50, 22);
    nvgFillColor(vg, theme::white());
    nvgFill(vg);
    ui::drawSymbol(vg, ui::Symbol::User, x + 22, 50, 28, theme::ink(), 2);
    ui::text(vg, x + 56, 50, name, 20, theme::kSemiBold, theme::white(), NVG_ALIGN_LEFT, 240);
    chip_ = {x - 4, 24, w + 72, 52};
    if (onUser_) ui::focusRing(vg, chip_.x, chip_.y, chip_.w, chip_.h, 26);
}

void PlayScreen::drawPeople(NVGcontext* vg) {
    ui::clearHints();
    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, 1280, 720);
    nvgFillColor(vg, theme::shade(0.55f));
    nvgFill(vg);
    const int n = int(people_.size());
    ui::fillRound(vg, kPanelX, 20, kPanelW, 104 + float(n) * ui::kRowPitch, 28, theme::panel());
    ui::text(vg, kPanelX + 26, 66, tr("Whose play time?"), 24, theme::kBold, theme::white());
    for (int i = 0; i < n; ++i) ui::panelRow(vg, row(i).x, row(i).y, row(i).w, i == person_ ? ui::Symbol::Check : ui::Symbol::User, people_[size_t(i)].name, false, i == row_);
    ui::drawHint(vg, theme::kRight, "B", tr("Back"));
}

void PlayScreen::drawReset(NVGcontext* vg) {
    ui::clearHints();
    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, 1280, 720);
    nvgFillColor(vg, theme::shade(0.55f));
    nvgFill(vg);
    const float x = kPanelX + 26, w = kPanelW - 52;
    ui::fillRound(vg, kPanelX, 20, kPanelW, answer(1).y + 56 + 26 - 20, 28, theme::panel());
    ui::text(vg, x, 66, tr("Reset play time?"), 24, theme::kBold, theme::white());
    ui::text(vg, x, 112, selected()->name, 20, theme::kSemiBold, theme::white(), NVG_ALIGN_LEFT, w);
    ui::text(vg, x, 142, people_.size() > 1 ? tr("Goes back to 0, for every user.") : tr("Goes back to 0."), 17, theme::kMedium, theme::muted(), NVG_ALIGN_LEFT, w);
    ui::text(vg, x, 168, tr("This cannot be undone."), 17, theme::kMedium, theme::muted(), NVG_ALIGN_LEFT, w);
    ui::panelRow(vg, answer(0).x, answer(0).y, w, ui::Symbol::Clock, tr("Keep it"), false, row_ == 0);
    ui::panelRow(vg, answer(1).x, answer(1).y, w, ui::Symbol::Restore, tr("Reset"), false, row_ == 1);
    ui::drawHint(vg, theme::kRight, "B", tr("Back"));
}

void PlayScreen::draw(NVGcontext* vg, uint64_t now) {
    ui::drawBackdrop(vg, ui::Behind::Page, now);
    ui::drawTitle(vg, tr("Play time"), kLeft);
    drawUser(vg);
    drawPick(vg);
    drawList(vg);
    if (choosing_) return drawPeople(vg);
    if (resetting_ && selected()) return drawReset(vg);
    ui::drawHintLeft(vg, kLeft, "B", tr("Back"));
    float right = theme::kRight;
    if (onUser_) right = ui::drawHint(vg, right, "A", tr("Choose"));
    else if (selected()) {
        right = ui::drawHint(vg, right, "A", onList_ ? tr("Options") : tr("Start"));
        if (!onList_) right = ui::drawHint(vg, right, "X", tr("Options"));
        else if (canReset()) right = ui::drawHint(vg, right, "X", tr("Reset time"));
    }
    if (pick_ >= 0) ui::drawHint(vg, right, "Y", tr("Find another"));
}

}  // namespace ltnx
