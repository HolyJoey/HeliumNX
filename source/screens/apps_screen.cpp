// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "screens/apps_screen.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <ctime>

#include "ui/background.hpp"
#include "ui/chrome.hpp"
#include "ui/theme.hpp"

namespace ltnx {
namespace {

constexpr int kCols = 7;
constexpr float kW = 146, kH = 219, kPitchX = (theme::kRight - theme::kMargin - kW) / (kCols - 1), kPitchY = 244;
constexpr float kTop = 106, kBottom = 654;
constexpr uint64_t kHoldMs = 550;

std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

char letterOf(const AppEntry& e) {
    const unsigned char c = e.name.empty() ? '#' : uint8_t(e.name[0]);
    return std::isalpha(c) ? char(std::toupper(c)) : '#';
}

// A homebrew with a forwarder is mostly a port of a game.
bool isGame(const AppEntry& e) { return e.kind == AppEntry::Kind::Game || e.appId; }

}  // namespace

const AppEntry* AppsScreen::selected() const { return sel_ >= 0 && sel_ < int(shown_.size()) ? &entries_[size_t(shown_[size_t(sel_)])] : nullptr; }

void AppsScreen::setEntries(const std::vector<AppEntry>& entries) {
    const std::string keep = selected() ? entryKey(*selected()) : "";
    entries_ = entries;
    touch_ = false;
    rebuild();
    for (size_t i = 0; i < shown_.size(); ++i)
        if (entryKey(entries_[size_t(shown_[i])]) == keep) sel_ = int(i);
}

void AppsScreen::setShowHidden(bool show) {
    if (showHidden_ == show) return;
    showHidden_ = show;
    rebuild();
}

void AppsScreen::rebuild() {
    const std::string f = lower(filter_);
    shown_.clear();
    for (size_t i = 0; i < entries_.size(); ++i) {
        const AppEntry& e = entries_[i];
        if (!showHidden_ && looks_.get(entryKey(e)).hidden) continue;
        if (kind_ != Kind::All && isGame(e) != (kind_ == Kind::Games)) continue;
        if (!f.empty() && lower(e.name).find(f) == std::string::npos && lower(e.ownName).find(f) == std::string::npos && lower(e.author).find(f) == std::string::npos) continue;
        shown_.push_back(int(i));
    }
    sel_ = std::clamp(sel_, 0, std::max(0, int(shown_.size()) - 1));
    scroll_.set(std::clamp(scroll_.to, 0.0f, maxScroll()));
}

void AppsScreen::select(const AppEntry& e) {
    const std::string key = entryKey(e);
    for (size_t i = 0; i < shown_.size(); ++i)
        if (entryKey(entries_[size_t(shown_[i])]) == key) moveTo(int(i), 0);
    scroll_.set(scroll_.to);
}

float AppsScreen::maxScroll() const {
    if (shown_.empty()) return 0;
    return std::max(0.0f, ui::rowOf(size_t(shown_.size() - 1), kCols) * kPitchY + kH + 24 - (kBottom - kTop));
}

void AppsScreen::moveTo(int index, uint64_t now) {
    sel_ = std::clamp(index, 0, std::max(0, int(shown_.size()) - 1));
    const float y = ui::rowOf(size_t(sel_), kCols) * kPitchY;
    float to = scroll_.to;
    if (y - 14 < to) to = y - 14;
    if (y + kH + 24 > to + kBottom - kTop) to = y + kH + 24 - (kBottom - kTop);
    to = std::clamp(to, 0.0f, maxScroll());
    if (now) scroll_.animate(scroll_.value(now), to, now, 260);
    else scroll_.set(to);
}

// The first app of the next letter, or of this one and then the one before.
void AppsScreen::jumpLetter(int dir, uint64_t now) {
    if (!selected()) return;
    auto letter = [&](int i) { return letterOf(entries_[size_t(shown_[size_t(i)])]); };
    const int n = int(shown_.size());
    int i = sel_;
    if (dir > 0) {
        while (i < n && letter(i) == letter(sel_)) ++i;
        if (i == n) return;
    } else {
        if (i > 0 && letter(i - 1) != letter(i)) --i;
        while (i > 0 && letter(i - 1) == letter(i)) --i;
    }
    moveTo(i, now);
}

void AppsScreen::startSearch() {
    std::string text;
    if (!p_.keyboard("Search apps and games", filter_, 32, text)) return;
    filter_ = text;
    kind_ = Kind::All;
    sel_ = 0;
    scroll_.set(0);
    rebuild();
}

int AppsScreen::at(float x, float y) const {
    if (y < kTop - 6 || y > kBottom || x < theme::kMargin) return -1;
    const float sy = y - kTop + scroll_.to;
    const int col = int((x - theme::kMargin) / kPitchX), row = int(sy / kPitchY), i = row * kCols + col;
    if (sy < 0 || col >= kCols || x - theme::kMargin - float(col) * kPitchX > kW || sy - float(row) * kPitchY > kH) return -1;
    return i < int(shown_.size()) ? i : -1;
}

int AppsScreen::wakeMs(uint64_t now) const {
    if (!touch_ || dragging_ || held_) return 1000;
    return now >= touchStart_ + kHoldMs ? 0 : int(touchStart_ + kHoldMs - now);
}

AppsScreen::Action AppsScreen::handle(const Input& in, uint64_t now) {
    if (in.down & BtnPlus) return Action::Exit;
    Action result = in.redraw ? Action::Redraw : Action::None;
    if ((in.down || in.touchBegan) && !status_.empty()) {
        status_.clear();
        result = Action::Redraw;
    }
    if (in.touchBegan) {
        touch_ = true;
        dragging_ = held_ = false;
        touchStart_ = now;
        touchX0_ = in.tx, touchY0_ = in.ty;
        scroll0_ = scroll_.value(now);
        scroll_.set(scroll0_);
        pressed_ = at(in.tx, in.ty);
        if (pressed_ >= 0) sel_ = pressed_;
        result = Action::Redraw;
    }
    if (touch_) {
        if (!dragging_ && !held_ && (std::fabs(in.tx - touchX0_) > 12 || std::fabs(in.ty - touchY0_) > 12)) dragging_ = true;
        if (dragging_) scroll_.set(std::clamp(scroll0_ - (in.ty - touchY0_), 0.0f, maxScroll())), result = Action::Redraw;
        if (!dragging_ && !held_ && pressed_ >= 0 && !addMode_ && now >= touchStart_ + kHoldMs) {
            held_ = true;
            return Action::Details;
        }
        if (!in.touchEnded) return result;
        touch_ = false;
        if (dragging_ || held_) return Action::Redraw;
        if (pressed_ >= 0) return addMode_ ? Action::TogglePin : Action::Launch;
        if (search_.has(in.tx, in.ty)) startSearch();
        for (int i = 0; i < 3; ++i)
            if (tabs_[i].has(in.tx, in.ty)) kind_ = Kind(i), sel_ = 0, scroll_.set(0), rebuild();
        return Action::Redraw;
    }

    if (in.down & BtnB) {
        if (filter_.empty()) return Action::Back;
        filter_.clear();  // first out of the search
        const AppEntry e = selected() ? *selected() : AppEntry {};
        rebuild();
        select(e);
        return Action::Redraw;
    }
    if (in.down & BtnY) {
        startSearch();
        return Action::Redraw;
    }
    if (in.down & (BtnZL | BtnZR)) {
        kind_ = Kind((int(kind_) + ((in.down & BtnZR) ? 1 : 2)) % 3);
        sel_ = 0;
        scroll_.set(0);
        rebuild();
        return Action::Redraw;
    }
    if (!selected()) return result;
    if (in.down & BtnA) return addMode_ ? Action::TogglePin : Action::Launch;
    if ((in.down & BtnX) && !addMode_) return Action::Details;
    if (in.down & (BtnL | BtnR)) {
        jumpLetter((in.down & BtnR) ? 1 : -1, now);
        return Action::Redraw;
    }
    const int n = int(shown_.size());
    if ((in.down & BtnRight) && sel_ + 1 < n) moveTo(sel_ + 1, now);
    else if ((in.down & BtnLeft) && sel_ > 0) moveTo(sel_ - 1, now);
    else if ((in.down & BtnDown) && sel_ / kCols < (n - 1) / kCols) moveTo(sel_ + kCols, now);
    else if ((in.down & BtnUp) && sel_ >= kCols) moveTo(sel_ - kCols, now);
    else return result;
    return Action::Redraw;
}

void AppsScreen::draw(NVGcontext* vg, uint64_t now) {
    ui::drawBackdrop(vg, ui::Behind::Page, now);
    const std::string title = !addMode_ ? "All apps" : addTo_.empty() ? "Add apps" : "Add to " + addTo_;
    float x = ui::drawTitle(vg, title.c_str(), theme::kMargin) + 40;
    static constexpr const char* kNames[] = {"Everything", "Games", "Homebrew"};
    for (int i = 0; i < 3; ++i) {
        const bool on = int(kind_) == i;
        const float w = ui::text(vg, x, ui::kTitleCy + 3, kNames[i], 20, theme::kSemiBold, theme::white(on ? 1 : 0.6f));
        if (on) ui::fillRound(vg, x, ui::kTitleCy + 20, w, 3, 1.5f, theme::white());
        tabs_[i] = {x - 15, 24, w + 30, 52};
        x += w + 30;
    }
    // The search: what is searched for, or an invitation.
    search_ = {theme::kRight - 280, 27, 280, 46};
    ui::fillRound(vg, search_.x, search_.y, search_.w, search_.h, 23, filter_.empty() ? theme::soft() : theme::white());
    const NVGcolor ink = filter_.empty() ? theme::white(0.85f) : theme::ink();
    ui::drawSymbol(vg, ui::Symbol::Search, search_.x + 26, search_.y + 23, 22, ink, 2);
    ui::text(vg, search_.x + 48, search_.y + 23, filter_.empty() ? "Search" : filter_, 18, theme::kMedium, ink, NVG_ALIGN_LEFT, 210);

    if (shown_.empty())
        ui::text(vg, theme::kMargin, 150, filter_.empty() ? "Nothing here." : "Nothing matches \xE2\x80\x9C" + filter_ + "\xE2\x80\x9D.", 20,
                 theme::kMedium, theme::white());
    {
        const ui::EnterScope enter(vg, 90);
        const float scroll = scroll_.value(now);
        const uint64_t today = uint64_t(std::time(nullptr));
        nvgSave(vg);
        nvgScissor(vg, 0, kTop - 16, 1280, kBottom - kTop + 16);
        ui::Rect focus;
        for (int i = std::max(0, int((scroll - kH) / kPitchY)) * kCols; i < int(shown_.size()); ++i) {
            const float cx = theme::kMargin + float(i % kCols) * kPitchX, cy = kTop + ui::rowOf(size_t(i), kCols) * kPitchY - scroll;
            if (cy > kBottom) break;
            const AppEntry& e = entries_[size_t(shown_[size_t(i)])];
            const AppLook& look = looks_.get(entryKey(e));
            const bool there = added(e);
            nvgGlobalAlpha(vg, look.hidden ? 0.4f : 1);
            ui::drawCover(vg, icons_, p_, e, cx, cy, kW, kH, 10);
            nvgGlobalAlpha(vg, 1);
            if (addMode_) {
                ui::fillRound(vg, cx + kW - 38, cy + 8, 30, 30, 15, there ? theme::white() : theme::shade(0.7f));
                ui::drawSymbol(vg, there ? ui::Symbol::Check : ui::Symbol::Plus, cx + kW - 23, cy + 23, 20, there ? theme::ink() : theme::white(), 2.4f);
            } else if (looks_.isNew(entryKey(e), today)) {
                ui::drawNewBadge(vg, cx + kW - 6, cy + 6);
            }
            if (i == sel_) focus = {cx, cy, kW, kH};
        }
        if (focus.w > 0) ui::focusRing(vg, focus.x, focus.y, focus.w, focus.h, 10);
        nvgRestore(vg);
    }

    float right = theme::kRight, left = theme::kMargin;
    const AppEntry* e = selected();
    if (e && addMode_) {
        right = ui::drawHint(vg, right, "A", added(*e) ? "Remove" : isPinned(layout_, *e) ? "Move here" : "Add");
    } else if (e) {
        right = ui::drawHint(vg, right, "A", "Start");
        right = ui::drawHint(vg, right, "X", "Launch options");
    }
    if (!status_.empty()) return ui::drawFooterNote(vg, left, status_, statusError_, right - left);
    left = ui::drawHintLeft(vg, left, "B", !filter_.empty() ? "End search" : addMode_ ? "Done" : "Back");
    left = ui::drawHintLeft(vg, left, "Y", "Search");
    left = ui::drawHintLeft(vg, left, "R", "Next letter");
    if (e) {  // the full name, and the folder when two share it
        std::string about = e->name + (e->folder.empty() ? "" : ", " + e->folder);
        if (looks_.get(entryKey(*e)).hidden) about += ", hidden";
        ui::text(vg, left, ui::kFooterCy, about, 18, theme::kMedium, theme::muted(), NVG_ALIGN_LEFT, right - left - 10);
    }
}

}  // namespace ltnx
