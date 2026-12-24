// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "screens/look_screen.hpp"

#include <dirent.h>
#include <nanovg.h>

#include <algorithm>
#include <cmath>

#include "core/log.hpp"
#include "ui/anim.hpp"
#include "ui/background.hpp"
#include "ui/chrome.hpp"
#include "ui/theme.hpp"
#include "ui/widgets.hpp"

namespace ltnx {
namespace {

constexpr float kLeft = 420, kWidth = theme::kRight - kLeft;  // right of the preview
constexpr float kGridY = 146;
constexpr float kPreviewW = 320, kPreviewH = 180, kPreviewY = 146;

bool isPicture(const std::string& name) {
    std::string l = name;
    std::transform(l.begin(), l.end(), l.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return l.ends_with(".png") || l.ends_with(".jpg") || l.ends_with(".jpeg");
}

}  // namespace

LookScreen::LookScreen(Platform& p, IconCache& icons) : p_(p), icons_(icons), grid_(p.sdRoot(), [&p] { p.setupWorkerThread(1); }) {}

LookScreen::Shape LookScreen::shape() const {
    switch (part_) {
        case Part::Background: return {3, 3, 256, 144, 274, 168};
        case Part::Cover: return {6, 2, 118, 177, 137.2f, 200};
        case Part::Logo: return {4, 4, 187, 105, 205.6f, 126};
        case Part::Icon: return {6, 3, 118, 118, 137.2f, 142};
    }
    return {};
}

std::string& LookScreen::value() {
    switch (part_) {
        case Part::Background: return look_.hero;
        case Part::Cover: return look_.cover;
        case Part::Logo: return look_.logo;
        case Part::Icon: break;
    }
    return look_.picture;
}

void LookScreen::open(const AppEntry& e, const AppLook& look) {
    entry_ = e;
    look_ = look;
    term_ = e.name;
    touchActive_ = false;
    openPart(Part::Background);
}

const char* LookScreen::partName() const {
    static constexpr const char* kNames[] = {"background", "cover", "logo", "icon"};
    return kNames[int(part_)];
}

void LookScreen::openPart(Part part) {
    part_ = part;
    own_.clear();
    if (DIR* d = opendir((p_.sdRoot() + "/config/HolyLauncher/pictures").c_str())) {
        while (const dirent* f = readdir(d))
            if (isPlainFileName(f->d_name) && isPicture(f->d_name) &&
                (!std::string_view(f->d_name).starts_with("sgdb-") || value() == f->d_name))  // not those of other apps
                own_.emplace_back(f->d_name);
        closedir(d);
    }
    std::sort(own_.begin(), own_.end());
    focus_ = top_ = 0;
    search(term_);
    for (int i = 0; i < count(); ++i)
        if (isCurrent(i)) moveTo(i);
}

void LookScreen::search(const std::string& name) {
    term_ = name;
    found_.clear();
    error_.clear();
    downloading_ = false;
    using U = SteamGrid::Use;
    static constexpr U kUses[] = {U::Background, U::Cover, U::Logo, U::Icon};
    grid_.search(name, kUses[int(part_)]);
    moveTo(std::min(focus_, count() - 1));
}

void LookScreen::close(NVGcontext* vg) {
    grid_.cancel();
    found_.clear();
    waiting_.clear();
    for (const auto& [id, image] : thumbs_)
        if (image) nvgDeleteImage(vg, image);
    thumbs_.clear();
}

bool LookScreen::isCurrent(int cell) const {
    if (cell == 0) return value().empty();
    cell -= 1;
    return cell < int(own_.size()) && own_[size_t(cell)] == value();
}

LookScreen::Action LookScreen::pick(int cell) {
    error_.clear();
    if (cell > int(own_.size())) {  // from SteamGridDB: fetch it in full first
        downloading_ = true;
        grid_.download(found_[size_t(cell - 1 - int(own_.size()))]);
        return Action::Redraw;
    }
    value() = cell == 0 ? std::string() : own_[size_t(cell - 1)];
    return Action::Changed;
}

void LookScreen::moveTo(int cell) {
    focus_ = std::clamp(cell, 0, count() - 1);
    const Shape s = shape();
    const int row = focus_ / s.cols;
    top_ = std::clamp(top_, std::max(0, row - s.rows + 1), row);
}

LookScreen::Action LookScreen::poll(NVGcontext* vg) {
    Action result = Action::None;
    if (grid_.pictureCount() != found_.size()) {
        found_ = grid_.pictures();
        result = Action::Redraw;
    }
    if (const auto s = grid_.state(); s != shownState_) shownState_ = s, result = Action::Redraw;
    wantThumbs(vg);
    for (auto& t : grid_.takeThumbs()) waiting_.push_back(std::move(t));
    if (!waiting_.empty()) {  // one a frame: decoding takes a few ms
        const SteamGrid::Thumb t = std::move(waiting_.front());
        waiting_.erase(waiting_.begin());
        int& image = thumbs_[t.key];
        if (!image && !t.data.empty())
            image = nvgCreateImageMem(vg, 0, const_cast<unsigned char*>(t.data.data()), int(t.data.size()));
        result = Action::Redraw;
    }
    std::string name;
    bool ok = false;
    if (grid_.finished(name, ok)) {
        downloading_ = false;
        result = Action::Redraw;
        if (ok) {
            value() = name;
            if (std::find(own_.begin(), own_.end(), name) == own_.end()) {
                own_.push_back(name);
                moveTo(int(own_.size()));  // it is one of the user's pictures now
            }
            LOG("look: %s has a picture from SteamGridDB", entry_.name.c_str());
            return Action::Changed;
        }
        error_ = "Could not download that picture.";
    }
    return result;
}

// Previews for what is on screen and a little around it; those far away are dropped.
void LookScreen::wantThumbs(NVGcontext* vg) {
    const int kCols = shape().cols, kRows = shape().rows;
    std::vector<GridPicture> wanted;
    std::set<int64_t> keep;
    auto rows = [&](int from, int to, bool load) {
        for (int cell = std::max(0, from * kCols); cell < std::min(count(), to * kCols); ++cell) {
            const int i = cell - 1 - int(own_.size());
            if (i < 0) continue;
            keep.insert(found_[size_t(i)].key());
            if (load && !thumbs_.contains(found_[size_t(i)].key())) wanted.push_back(found_[size_t(i)]);
        }
    };
    rows(top_, top_ + kRows, true);
    rows(top_ + kRows, top_ + kRows + 2, true);
    rows(top_ - 1, top_, true);
    rows(top_ - 6, top_ + kRows + 6, false);
    grid_.want(std::move(wanted));
    for (auto it = thumbs_.begin(); it != thumbs_.end();) {
        if (keep.contains(it->first) || drawn_.contains(it->first)) {  // drawn: the GPU may still read it
            ++it;
            continue;
        }
        if (it->second) nvgDeleteImage(vg, it->second);
        grid_.forget(it->first);
        it = thumbs_.erase(it);
    }
}

LookScreen::Action LookScreen::handle(const Input& in) {
    if (in.down & BtnPlus) return Action::Exit;
    const Shape s = shape();
    const int lastTop = std::max(0, (count() - 1) / s.cols - s.rows + 1);
    if (in.touchBegan) {
        touchActive_ = true;
        dragged_ = false;
        touchX0_ = in.tx, touchY0_ = in.ty;
        top0_ = top_;
    }
    if (touchActive_) {
        const float dy = touchY0_ - in.ty;
        if (std::fabs(dy) > 14 && touchY0_ > kGridY) dragged_ = true;
        if (dragged_) top_ = std::clamp(top0_ + int(std::lround(dy / s.pitchY)), 0, lastTop);
        if (!in.touchEnded) return dragged_ ? Action::Redraw : Action::None;
        touchActive_ = false;
        if (dragged_) return Action::Redraw;
        for (int i = 0; i < 4; ++i)
            if (tabs_[i].has(in.tx, in.ty)) {
                openPart(Part(i));
                return Action::Redraw;
            }
        const float x = in.tx - kLeft, y = in.ty - kGridY;
        const int col = int(x / s.pitchX), row = int(y / s.pitchY), cell = (top_ + row) * s.cols + col;
        if (x < 0 || y < 0 || col >= s.cols || row >= s.rows || cell >= count()) return Action::Redraw;
        focus_ = cell;
        return pick(cell);
    }

    if (in.down & BtnB) return Action::Back;
    if (in.down & BtnX) return Action::Refresh;
    if (in.down & BtnMinus) return Action::Phone;
    if (in.down & BtnY) {
        std::string text;
        if (p_.keyboard("Name to look for on SteamGridDB", term_, 64, text) && !text.empty()) search(text);
        return Action::Redraw;
    }
    if (in.down & (BtnZL | BtnZR | BtnL | BtnR)) {
        openPart(Part((int(part_) + ((in.down & (BtnZR | BtnR)) ? 1 : 3)) % 4));
        return Action::Redraw;
    }
    if (in.down & BtnA) return pick(focus_);
    const int dx = (in.down & BtnRight) ? 1 : (in.down & BtnLeft) ? -1 : 0;
    const int dy = (in.down & BtnDown) ? 1 : (in.down & BtnUp) ? -1 : 0;
    if (dx) moveTo(focus_ + dx);
    else if (dy < 0 ? focus_ >= s.cols : dy > 0 && focus_ / s.cols < (count() - 1) / s.cols) moveTo(focus_ + dy * s.cols);
    return dx || dy || in.redraw ? Action::Redraw : Action::None;
}

std::string LookScreen::statusLine() {
    if (!error_.empty()) return error_;
    if (downloading_) return "Downloading the picture\xE2\x80\xA6";
    using S = SteamGrid::State;
    switch (grid_.state()) {
        case S::Working: return "Looking for \xE2\x80\x9C" + term_ + "\xE2\x80\x9D on SteamGridDB\xE2\x80\xA6";
        case S::Ready: {
            const std::string all = std::to_string(found_.size()) + (found_.size() == 1 ? " picture" : " pictures") + " from SteamGridDB";
            const int i = focus_ - 1 - int(own_.size());
            if (i < 0 || i >= int(found_.size())) return all + " for \xE2\x80\x9C" + grid_.gameName() + "\xE2\x80\x9D.";
            const GridPicture& g = found_[size_t(i)];
            return all + ". This one is for " + g.game + ".";
        }
        case S::NoKey: return "No SteamGridDB key yet. Type yours in under Settings > Look.";
        case S::Offline: return "SteamGridDB did not answer. Is the console online?";
        case S::BadKey: return "SteamGridDB did not accept the key. Change it under Settings > Look.";
        case S::NotFound: return "SteamGridDB has nothing for \xE2\x80\x9C" + term_ + "\xE2\x80\x9D. Press Y to try another name.";
        case S::Idle: break;
    }
    return {};
}

void LookScreen::drawCell(NVGcontext* vg, int cell, const ui::Rect& r) {
    const bool logo = part_ == Part::Logo;
    Icon icon;
    std::string note;
    if (cell == 0) {
        if (part_ == Part::Icon) {
            IconSource src;
            if (ui::ownIconSource(p_, entry_, src)) icon = icons_.get(entryKey(entry_), src, 128);
        } else {
            static constexpr ArtKind kKinds[] = {ArtKind::Hero, ArtKind::Cover, ArtKind::Logo};
            if (const std::string path = ui::foundArtOf(entry_, kKinds[int(part_)]); !path.empty()) {
                IconSource src;
                src.realPath = path;
                icon = icons_.get(path, src, int(r.w), int(r.h), logo ? Fit::Inside : Fit::Crop);
            }
        }
        note = part_ == Part::Icon ? "Its own" : "Automatic";
    } else if (cell <= int(own_.size())) {
        const std::string& name = own_[size_t(cell - 1)];
        IconSource src;
        src.realPath = p_.sdRoot() + "/config/HolyLauncher/pictures/" + name;
        icon = icons_.get("thumb:" + name, src, int(r.w), int(r.h), logo ? Fit::Inside : Fit::Crop);
        if (icon.failed) note = "Cannot be read";
    } else if (const auto it = thumbs_.find(found_[size_t(cell - 1 - int(own_.size()))].key()); it != thumbs_.end()) {
        drawn_.insert(it->first);
        icon.image = it->second;
        if (icon.image) nvgImageSize(vg, icon.image, &icon.w, &icon.h);
        else note = "No preview";
    }
    ui::fillRound(vg, r.x, r.y, r.w, r.h, 12, theme::card());
    if (icon.image && icon.w > 0 && icon.h > 0) {
        const float pad = logo ? 14 : 0;
        const float kx = (r.w - 2 * pad) / float(icon.w), ky = (r.h - 2 * pad) / float(icon.h), k = logo ? std::min(kx, ky) : std::max(kx, ky);
        const float w = float(icon.w) * k, h = float(icon.h) * k;
        const ui::Rect at {r.x + (r.w - w) / 2, r.y + (r.h - h) / 2, w, h};
        ui::fillImageAt(vg, icon.image, logo ? at : r, logo ? 0 : 12, at);
    }
    if (!note.empty()) {
        if (icon.image) ui::fillRound(vg, r.x + 8, r.y + r.h - 34, r.w - 16, 26, 13, theme::shade(0.8f));
        ui::text(vg, r.x + r.w / 2, icon.image ? r.y + r.h - 21 : r.y + r.h / 2, note, 15, theme::kSemiBold, theme::white(), NVG_ALIGN_CENTER, r.w - 24);
    }
    if (isCurrent(cell)) {
        ui::fillRound(vg, r.x + r.w - 36, r.y + 8, 28, 28, 14, theme::white());
        ui::drawSymbol(vg, ui::Symbol::Check, r.x + r.w - 22, r.y + 22, 18, theme::ink(), 2.6f);
    }
}

// The app as the home screen shows it, small.
void LookScreen::drawPreview(NVGcontext* vg) {
    const float x = theme::kMargin, y = kPreviewY;
    ui::fillRound(vg, x, y, kPreviewW, kPreviewH, 16, theme::card());
    if (const std::string path = ui::artOf(p_, entry_, ArtKind::Hero); !path.empty()) {
        IconSource src;
        src.realPath = path;
        if (const Icon back = icons_.get(path, src, int(kPreviewW), int(kPreviewH), Fit::Crop); back.image) ui::fillImage(vg, back.image, x, y, kPreviewW, kPreviewH, 16);
    }
    nvgBeginPath(vg);
    nvgRoundedRect(vg, x, y, kPreviewW, kPreviewH, 16);
    nvgFillPaint(vg, nvgLinearGradient(vg, x, y, x + kPreviewW * 0.7f, y, theme::shade(0.7f), theme::shade(0)));
    nvgFill(vg);
    ui::drawLogo(vg, icons_, p_, entry_, x + 18, y + kPreviewH - 18, 150, 80);
    ui::drawCover(vg, icons_, p_, entry_, x, y + kPreviewH + 20, 152, 228, 12);
    ui::drawIcon(vg, icons_, p_, entry_, x + 172, y + kPreviewH + 20, 116, 18);
    ui::text(vg, x, y + kPreviewH + 278, entry_.name, 22, theme::kBold, theme::white(), NVG_ALIGN_LEFT, kPreviewW);
}

void LookScreen::draw(NVGcontext* vg, uint64_t now) {
    ui::drawBackdrop(vg, ui::Behind::Page, now);
    const ui::EnterScope enter(vg, 90);
    ui::drawTitle(vg, "Artwork and icon", theme::kMargin);
    static constexpr const char* kNames[] = {"Background", "Cover", "Logo", "Icon"};
    float x = kLeft;
    for (int i = 0; i < 4; ++i) {
        const bool on = int(part_) == i;
        const float w = ui::text(vg, x, ui::kTitleCy + 3, kNames[i], 20, theme::kSemiBold, theme::white(on ? 1 : 0.6f));
        if (on) ui::fillRound(vg, x, ui::kTitleCy + 20, w, 3, 1.5f, theme::white());
        tabs_[i] = {x - 15, 24, w + 30, 52};
        x += w + 30;
    }
    drawPreview(vg);
    ui::text(vg, kLeft, 112, statusLine(), 17, theme::kMedium, theme::white(0.85f), NVG_ALIGN_LEFT, kWidth);
    drawn_.clear();
    const Shape s = shape();
    ui::Rect focus;
    for (int row = 0; row < s.rows; ++row)
        for (int col = 0; col < s.cols; ++col) {
            const int cell = (top_ + row) * s.cols + col;
            if (cell >= count()) break;
            const ui::Rect r {kLeft + float(col) * s.pitchX, kGridY + float(row) * s.pitchY, s.w, s.h};
            drawCell(vg, cell, r);
            if (cell == focus_) focus = r;
        }
    if (focus.w > 0) ui::focusRing(vg, focus.x, focus.y, focus.w, focus.h, 12);

    float left = ui::drawHintLeft(vg, theme::kMargin, "B", "Back");
    left = ui::drawHintLeft(vg, left, "Y", "Search another name");
    left = ui::drawHintLeft(vg, left, "X", "Find it all again");
    left = ui::drawHintLeft(vg, left, "R", "Next kind");
    ui::drawHintLeft(vg, left, "\xE2\x80\x93", "From your phone");
    ui::drawHint(vg, theme::kRight, "A", "Use this");
}

}  // namespace ltnx
