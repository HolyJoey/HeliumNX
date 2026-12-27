// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "screens/screenshots_screen.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <ctime>

#include "core/clock.hpp"
#include "core/log.hpp"
#include "ui/background.hpp"
#include "ui/chrome.hpp"
#include "ui/theme.hpp"
#include "ui/widgets.hpp"

namespace ltnx {
namespace {

constexpr int kCols = 4;
constexpr float kTop = 100, kBottom = 720 - 66, kGap = 16;
constexpr float kW = (theme::kRight - theme::kMargin - kGap * (kCols - 1)) / kCols, kH = kW * 9 / 16;
constexpr float kPitchX = kW + kGap, kPitchY = kH + kGap;

IconSource fileOf(const Platform& p, const Shot& s) {
    IconSource src;
    src.realPath = p.sdRoot() + s.path;
    return src;
}

}  // namespace

ScreenshotsScreen::ScreenshotsScreen(Platform& p, IconCache& icons) : p_(p), icons_(icons), finder_(p.sdRoot(), [&p] { p.setupWorkerThread(1); }) {}

void ScreenshotsScreen::open(const AppSettings& settings) {
    settings_ = settings;
    albums_ = findAlbums(p_.sdRoot(), p_.systemFacts().storage == "emuMMC");
    load(0);
}

void ScreenshotsScreen::load(size_t album) {
    album_ = album;
    list_ = {};
    note_.clear();
    again_ = -1;
    sel_ = 0;
    full_ = touch_ = false;
    scroll_.set(0);
    if (album_ < albums_.size()) {
        LOG("screenshots: %s, %s", albums_[album_].name.c_str(), albums_[album_].path.c_str());
        finder_.start(albums_[album_].path);
    }
}

void ScreenshotsScreen::close() {
    again_ = sel_, againFull_ = full_;
    finder_.stop();
    list_ = {};
}

void ScreenshotsScreen::reopen() {
    const int at = again_;
    const bool full = againFull_;
    load(album_);
    again_ = at, againFull_ = full;
}

bool ScreenshotsScreen::poll() {
    if (!finder_.poll(list_)) return false;
    if (again_ >= 0 && again_ < int(list_.shots.size())) {
        full_ = false;
        const bool motion = settings_.motion;
        settings_.motion = false;
        moveTo(again_, 0);
        settings_.motion = motion;
        full_ = againFull_;
    }
    again_ = -1;
    return true;
}

float ScreenshotsScreen::maxScroll() const {
    if (list_.shots.empty()) return 0;
    return std::max(0.0f, ui::rowOf(size_t(list_.shots.size() - 1), kCols) * kPitchY + kH + 14 - (kBottom - kTop));
}

void ScreenshotsScreen::moveTo(int index, uint64_t now) {
    sel_ = std::clamp(index, 0, std::max(0, int(list_.shots.size()) - 1));
    const float y = ui::rowOf(size_t(sel_), kCols) * kPitchY;
    float to = scroll_.to;
    if (y - 12 < to) to = y - 12;
    if (y + kH + 14 > to + kBottom - kTop) to = y + kH + 14 - (kBottom - kTop);
    to = std::clamp(to, 0.0f, maxScroll());
    if (settings_.motion && !full_) scroll_.animate(scroll_.value(now), to, now, 220);
    else scroll_.set(to);
}

int ScreenshotsScreen::at(float x, float y) const {
    if (y < kTop - 6 || y > kBottom || x < theme::kMargin) return -1;
    const float sy = y - kTop + scroll_.to;
    if (sy < 0) return -1;
    const int col = int((x - theme::kMargin) / kPitchX), i = int(sy / kPitchY) * kCols + col;
    return col < kCols && i < int(list_.shots.size()) ? i : -1;
}

ScreenshotsScreen::Action ScreenshotsScreen::handle(const Input& in, uint64_t now) {
    if (in.down & BtnPlus) return Action::Exit;
    const Action idle = in.redraw ? Action::Redraw : Action::None;
    const int n = int(list_.shots.size());
    if (in.touchBegan) {
        touch_ = true;
        dragging_ = false;
        touchX0_ = in.tx, touchY0_ = in.ty;
        scroll0_ = scroll_.value(now);
        if (!full_) scroll_.set(scroll0_);
    }
    if (touch_) {
        if (std::fabs(in.tx - touchX0_) > 12 || std::fabs(in.ty - touchY0_) > 12) dragging_ = true;
        if (dragging_ && !full_) scroll_.set(std::clamp(scroll0_ - (in.ty - touchY0_), 0.0f, maxScroll()));
        if (!in.touchEnded) return dragging_ ? Action::Redraw : idle;
        touch_ = false;
        if (full_) {  // a swipe goes to the next one, a tap closes it
            const float dx = in.tx - touchX0_;
            if (dragging_ && std::fabs(dx) > 60) moveTo(sel_ + (dx < 0 ? 1 : -1), now);
            else if (!dragging_) full_ = false;
        } else if (!dragging_) {
            if (const int i = at(in.tx, in.ty); i >= 0) sel_ = i, full_ = true;
        }
        return Action::Redraw;
    }
    if (in.down & BtnB) {
        if (!full_) return Action::Back;
        full_ = false;
        return Action::Redraw;
    }
    if ((in.down & BtnX) && !full_ && albums_.size() > 1) {
        load((album_ + 1) % albums_.size());
        return Action::Redraw;
    }
    if ((in.down & BtnMinus) && !full_ && p_.canOpenAlbum()) return Action::Album;
    if ((in.down & BtnY) && (n || !list_.videos.empty())) return Action::Phone;
    if (n == 0) return idle;
    if (in.down) note_.clear();
    if ((in.down & BtnX) && full_) return Action::Background;
    if (in.down & BtnA) full_ = !full_;
    else if (in.down & (BtnRight | BtnR)) moveTo(sel_ + (full_ || (in.down & BtnRight) ? 1 : kCols * 3), now);
    else if (in.down & (BtnLeft | BtnL)) moveTo(sel_ - (full_ || (in.down & BtnLeft) ? 1 : kCols * 3), now);
    else if ((in.down & BtnDown) && !full_ && sel_ / kCols < (n - 1) / kCols) moveTo(sel_ + kCols, now);
    else if ((in.down & BtnUp) && !full_ && sel_ >= kCols) moveTo(sel_ - kCols, now);
    else return idle;
    return Action::Redraw;
}

std::string ScreenshotsScreen::when(const Shot& s) const {
    auto part = [&](size_t from, size_t count) { return std::atoi(s.stamp.substr(from, count).c_str()); };
    std::tm tm {};
    tm.tm_year = part(0, 4) - 1900, tm.tm_mon = std::clamp(part(4, 2), 1, 12) - 1, tm.tm_mday = part(6, 2);
    tm.tm_hour = part(8, 2), tm.tm_min = part(10, 2), tm.tm_isdst = -1;
    std::mktime(&tm);  // the day of the week
    const ClockText clock = clockText(tm, settings_, false);
    return dateText(tm, settings_) + " " + std::to_string(tm.tm_year + 1900) + ", " + clock.time + (clock.suffix.empty() ? "" : " " + clock.suffix);
}

void ScreenshotsScreen::drawOne(NVGcontext* vg) {
    const Shot& s = list_.shots[size_t(sel_)];
    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, 1280, 720);
    nvgFillColor(vg, nvgRGB(0, 0, 0));
    nvgFill(vg);
    const Icon icon = icons_.get("shot:" + s.path, fileOf(p_, s), 1280, 720, Fit::Inside);
    if (icon.image) {
        const float scale = std::min(1280 / float(icon.w), 720 / float(icon.h)), w = float(icon.w) * scale, h = float(icon.h) * scale;
        ui::fillImage(vg, icon.image, 640 - w / 2, 360 - h / 2, w, h, 0);
    } else if (icon.failed) {
        ui::text(vg, 640, 360, "This picture cannot be read.", 20, theme::kMedium, theme::white(), NVG_ALIGN_CENTER);
    }
    nvgBeginPath(vg);
    nvgRect(vg, 0, 600, 1280, 120);
    nvgFillPaint(vg, nvgLinearGradient(vg, 0, 600, 0, 675, theme::shade(0), theme::shade(0.9f)));
    nvgFill(vg);
    const float left = ui::drawHintLeft(vg, theme::kMargin, "B", "Back");
    ui::text(vg, left, ui::kFooterCy, !note_.empty() ? note_ : when(s) + "   " + std::to_string(sel_ + 1) + " of " + std::to_string(list_.shots.size()), 18, theme::kMedium, theme::white());
    const float right = ui::drawHint(vg, theme::kRight, "Y", "To your phone");
    ui::drawHint(vg, right, "X", "Use as background");
}

void ScreenshotsScreen::draw(NVGcontext* vg, uint64_t now) {
    if (full_ && sel_ < int(list_.shots.size())) return drawOne(vg);
    ui::drawBackdrop(vg, ui::Behind::Page, now);
    ui::drawTitle(vg, "Screenshots", theme::kMargin);
    if (album_ < albums_.size()) {
        std::string about = albums_[album_].name;
        if (!finder_.working()) {
            const size_t n = list_.shots.size();
            about += ", " + std::to_string(n) + (n == 1 ? " picture" : " pictures");
            if (const size_t v = list_.videos.size()) about += ", " + std::to_string(v) + (v == 1 ? " video" : " videos") + (p_.canOpenAlbum() ? " (in the album)" : " (on your phone only)");
        }
        ui::text(vg, theme::kRight, ui::kTitleCy, about, 18, theme::kMedium, theme::muted(), NVG_ALIGN_RIGHT);
    }
    if (list_.shots.empty()) {
        const std::string text = finder_.working() ? "Looking\xE2\x80\xA6" : "No screenshots on the SD card. Those saved to the console itself are only in Nintendo's album.";
        ui::text(vg, theme::kMargin, 150, text, 20, theme::kMedium, theme::white(), NVG_ALIGN_LEFT, theme::kRight - theme::kMargin);
    } else {
        const ui::EnterScope enter(vg, 90);
        const float scroll = scroll_.value(now);
        nvgSave(vg);
        nvgScissor(vg, 0, kTop - 14, 1280, kBottom - kTop + 14);
        ui::Rect focus;
        for (int i = std::max(0, int((scroll - kH) / kPitchY)) * kCols; i < int(list_.shots.size()); ++i) {
            const float x = theme::kMargin + float(i % kCols) * kPitchX, y = kTop + ui::rowOf(size_t(i), kCols) * kPitchY - scroll;
            if (y > kBottom) break;
            const Shot& s = list_.shots[size_t(i)];
            const Icon icon = icons_.get("shot:" + s.path, fileOf(p_, s), int(kW), int(kH), Fit::Crop);
            if (icon.image) ui::fillImage(vg, icon.image, x, y, kW, kH, 10);
            else ui::fillRound(vg, x, y, kW, kH, 10, theme::card());
            if (icon.failed) ui::drawSymbol(vg, ui::Symbol::Picture, x + kW / 2, y + kH / 2, 34, theme::white(0.5f));
            if (i == sel_) focus = {x, y, kW, kH};
        }
        if (focus.w > 0) ui::focusRing(vg, focus.x, focus.y, focus.w, focus.h, 10);
        nvgRestore(vg);
    }
    const float left = ui::drawHintLeft(vg, theme::kMargin, "B", "Back");
    float right = theme::kRight;
    if (sel_ < int(list_.shots.size())) {
        if (note_.empty()) ui::text(vg, left, ui::kFooterCy, when(list_.shots[size_t(sel_)]), 18, theme::kMedium, theme::muted());
        right = ui::drawHint(vg, right, "A", "Full screen");
    }
    if (!list_.shots.empty() || !list_.videos.empty()) right = ui::drawHint(vg, right, "Y", "To your phone");
    if (albums_.size() > 1) right = ui::drawHint(vg, right, "X", ("Those of " + albums_[(album_ + 1) % albums_.size()].name).c_str());
    if (p_.canOpenAlbum()) ui::drawHint(vg, right, "\xE2\x80\x93", "Album");
    if (!note_.empty()) ui::text(vg, left, ui::kFooterCy, note_, 18, theme::kMedium, theme::white());
}

}  // namespace ltnx
