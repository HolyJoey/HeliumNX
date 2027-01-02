// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "screens/look_screen.hpp"
#include "core/i18n.hpp"

#include <dirent.h>
#include <nanovg.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "core/fs.hpp"
#include "core/http.hpp"
#include "core/log.hpp"
#include "core/text.hpp"
#include "gfx/at_end.hpp"
#include "ui/anim.hpp"
#include "ui/background.hpp"
#include "ui/chrome.hpp"
#include "ui/theme.hpp"
#include "ui/widgets.hpp"

namespace ltnx {
namespace {

constexpr float kLeft = 420, kWidth = theme::kRight - kLeft;  // right of the preview
constexpr float kGridY = 146;
constexpr float kGameH = 52, kGamePitch = 58;
constexpr int kGameRows = 8;
constexpr float kMaxZoom = 3;
constexpr const char* kNoMemory = "Not enough memory for this picture now. Try another one.";
constexpr const char* kPictures = "/config/HeliumNX/pictures/";
constexpr float kPreviewW = 320, kPreviewH = 180, kPreviewY = 146;

}  // namespace

LookScreen::LookScreen(Platform& p, IconCache& icons) : p_(p), icons_(icons), grid_([&p] { p.setupWorkerThread(1); }) {}

LookScreen::Shape LookScreen::shape() const {
    switch (part_) {
        case Part::Background:
        case Part::Card: return {3, 3, 256, 144, 274, 168};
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
        case Part::Card: return look_.card;
        case Part::Icon: break;
    }
    return look_.picture;
}

std::vector<LookScreen::Part> LookScreen::parts() const {
    if (stage_) return {Part::Background, Part::Card, Part::Cover, Part::Logo, Part::Icon};
    return {Part::Background, Part::Cover, Part::Logo, Part::Icon};
}

void LookScreen::open(const AppEntry& e, const AppLook& look, bool stage) {
    stage_ = stage;
    entry_ = e;
    look_ = look;
    game_ = {look.game, look.gameName};
    term_ = look.gameName.empty() ? e.name : look.gameName;
    mode_ = Mode::Pictures;
    touchActive_ = false;
    openPart(Part::Background);
}

const char* LookScreen::partName() const {
    static constexpr const char* kNames[] = {"background", "cover", "logo", "icon", "Stage card"};
    return kNames[int(part_)];
}

void LookScreen::openPart(Part part) {
    part_ = part;
    own_.clear();
    if (!foldersMade_)  // so that they are there to put pictures in
        for (const std::string_view f : kPictureFolders) fs::makeDirs(kPictures + std::string(f.substr(0, f.size() - 1)));
    foldersMade_ = true;
    readOwn(folder());  // those for this kind first
    readOwn({});
    focus_ = top_ = 0;
    search(term_);
    for (int i = 0; i < count(); ++i)
        if (isCurrent(i)) moveTo(i);
}

void LookScreen::readOwn(const std::string& folder) {
    const size_t from = own_.size();
    if (DIR* d = opendir((p_.sdRoot() + kPictures + folder).c_str())) {
        while (const dirent* f = readdir(d)) {
            const std::string_view name = f->d_name;
            const bool made = name.starts_with("sgdb-") || name.starts_with("cut-");  // by HeliumNX, for one app
            if (name[0] != '.' && isPlainFileName(name) && isPictureName(name) && (!made || value() == folder + f->d_name)) own_.push_back(folder + f->d_name);
        }
        closedir(d);
    }
    std::sort(own_.begin() + std::ptrdiff_t(from), own_.end());
}

void LookScreen::search(const std::string& name) {
    term_ = name;
    found_.clear();
    error_.clear();
    downloading_ = opening_ = false;
    games_.clear();
    using U = SteamGrid::Use;
    static constexpr U kUses[] = {U::Background, U::Cover, U::Logo, U::Icon, U::Background};
    grid_.search(name, kUses[int(part_)], game_);
    moveTo(std::min(focus_, count() - 1));
}

void LookScreen::close(NVGcontext* vg) {
    grid_.cancel();
    found_.clear();
    waiting_.clear();
    for (const auto& [id, image] : thumbs_)
        if (image) nvgDeleteImage(vg, image);
    thumbs_.clear();
    leaveAdjust();
    if (oldImage_) nvgDeleteImage(vg, oldImage_);
    oldImage_ = 0;
    mode_ = Mode::Pictures;
}

bool LookScreen::isCurrent(int cell) const {
    if (cell == 0) return value().empty();
    cell -= 1;
    return cell < int(own_.size()) && own_[size_t(cell)] == value();
}

// Before a picture is opened in full: a large one needs 50 MB for a moment.
void LookScreen::makeRoom() {
    icons_.dropUnused();
    p_.freePictureMemory();
}

LookScreen::Action LookScreen::pick(int cell) {
    error_.clear();
    opening_ = false;
    if (cell > int(own_.size())) {  // from SteamGridDB: fetch it in full first
        downloading_ = true;
        makeRoom();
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

// ---- the list of games ----

void LookScreen::moveInGames(int row) {
    gameFocus_ = std::clamp(row, 0, gameRows() - 1);
    gameTop_ = std::clamp(gameTop_, std::max(0, gameFocus_ - kGameRows + 1), gameFocus_);
}

LookScreen::Action LookScreen::pickGame(int row) {
    if (row == 0) {
        std::string text;
        if (!p_.keyboard(tr("Name to look for on SteamGridDB"), term_, 64, text) || text.empty()) return Action::Redraw;
        game_ = {};
        search(text);
        toFirstGame_ = true;
        gameTop_ = 0;
        return Action::Redraw;
    }
    const bool best = row > int(games_.size());
    const std::string name = best ? entry_.name : games_[size_t(row - 1)].name;
    game_ = best ? GridGame {} : games_[size_t(row - 1)];
    look_.game = game_.id, look_.gameName = game_.name;
    mode_ = Mode::Pictures;
    focus_ = top_ = 0;
    search(name);
    LOG("look: %s is %s on SteamGridDB", entry_.name.c_str(), best ? "the best match" : name.c_str());
    return Action::Game;
}

LookScreen::Action LookScreen::handleGames(const Input& in) {
    if (in.touchBegan) touchActive_ = true, touchX0_ = in.tx, touchY0_ = in.ty, top0_ = gameTop_, dragged_ = false;
    if (touchActive_) {
        const float dy = touchY0_ - in.ty;
        if (std::fabs(dy) > 14) dragged_ = true;
        if (dragged_) gameTop_ = std::clamp(top0_ + int(std::lround(dy / kGamePitch)), 0, std::max(0, gameRows() - kGameRows));
        if (!in.touchEnded) return dragged_ ? Action::Redraw : Action::None;
        touchActive_ = false;
        if (!dragged_)
            for (const auto& [row, rect] : gameHits_)
                if (rect.has(in.tx, in.ty) && row < gameRows()) {
                    gameFocus_ = row;
                    return pickGame(row);
                }
        return Action::Redraw;
    }
    if (in.down & (BtnB | BtnY)) {
        mode_ = Mode::Pictures;
        return Action::Redraw;
    }
    if (in.down & BtnA) return pickGame(std::min(gameFocus_, gameRows() - 1));
    if (in.down & (BtnUp | BtnDown)) {
        toFirstGame_ = false;
        moveInGames(gameFocus_ + ((in.down & BtnDown) ? 1 : -1));
        return Action::Redraw;
    }
    return in.redraw ? Action::Redraw : Action::None;
}

void LookScreen::drawGames(NVGcontext* vg) {
    gameHits_.clear();
    moveInGames(gameFocus_);
    const int64_t now = game_.id ? game_.id : found_.empty() || games_.empty() ? 0 : games_[0].id;
    for (int row = gameTop_; row < std::min(gameRows(), gameTop_ + kGameRows); ++row) {
        const ui::Rect r {kLeft, kGridY + float(row - gameTop_) * kGamePitch, kWidth, kGameH};
        ui::fillRound(vg, r.x, r.y, r.w, r.h, 16, theme::card());
        const float cy = r.y + r.h / 2;
        const bool isGame = row > 0 && row <= int(games_.size());
        ui::Symbol symbol = row == 0 ? ui::Symbol::Pencil : ui::Symbol::Restore;
        std::string label = row == 0 ? tr("Type another name\xE2\x80\xA6") : tr("Back to the best match");
        if (isGame) {
            const GridGame& g = games_[size_t(row - 1)];
            symbol = g.id == now ? ui::Symbol::Check : ui::Symbol::Controller;
            label = g.name;
            ui::text(vg, r.x + r.w - 22, cy, g.year ? std::to_string(g.year) : tr("No year"), 18, theme::kMedium, theme::muted(), NVG_ALIGN_RIGHT);
        }
        ui::drawSymbol(vg, symbol, r.x + 30, cy, 22, theme::white());
        ui::text(vg, r.x + 60, cy, label, 19, theme::kSemiBold, theme::white(), NVG_ALIGN_LEFT, r.w - 160);
        gameHits_.emplace_back(row, r);
        if (row == gameFocus_) ui::focusRing(vg, r.x, r.y, r.w, r.h, 16);
    }
}

// ---- the part of a background that is shown ----

// The whole picture is not kept on the SD card, so it comes from SteamGridDB again when it can.
void LookScreen::startAdjust() {
    error_.clear();
    GridPicture picture;
    std::string path, name;
    int64_t id = 0;
    ownStart_ = false;
    startCut_ = {};
    baseFolder_.clear();
    const int found = focus_ - 1 - int(own_.size());
    if (found >= 0) {
        picture = found_[size_t(found)];
        id = picture.id;
    } else if (focus_ > 0) {
        name = own_[size_t(focus_ - 1)];
        path = kPictures + name;
        const std::string leaf = name.substr(baseFolder_.assign(folderOf(name)).size());
        base_ = leaf;
        ownStart_ = parseCutName(leaf, base_, startCut_);
        long long number = 0;
        if (std::sscanf(base_.c_str(), "sgdb-back-%lld.", &number) == 1) id = number;
        else if (ownStart_ && fs::exists(kPictures + baseFolder_ + base_)) path = kPictures + baseFolder_ + base_;
        else if (ownStart_) ownStart_ = false, base_ = leaf;  // that picture is gone: go on with what there is
    } else {
        const std::string full = ui::foundArtOf(entry_, ArtKind::Hero);
        if (full.empty()) {
            error_ = tr("There is no background yet.");
            return;
        }
        path = full.substr(p_.sdRoot().size());
        base_ = full.substr(full.rfind('/') + 1);
        id = ui::foundBackId(entry_);
        if (!id && !found_.empty()) id = found_[0].id;  // from before the number was kept: the best rated one
    }
    if (id) {
        if (const auto it = std::find_if(found_.begin(), found_.end(), [&](const GridPicture& g) { return g.id == id; }); it != found_.end()) picture = *it;
        base_ = "sgdb-back-" + std::to_string(id) + ".jpg";
    }
    fromGrid_ = id != 0;
    opening_ = true;
    downloading_ = false;
    makeRoom();
    grid_.openSource(picture, path);
}

float LookScreen::room(bool across) const {
    if (!imageW_ || !imageH_) return 0;
    const float k = std::max(1280 / float(imageW_), 720 / float(imageH_)) * zoom_;
    return std::max(0.0f, across ? float(imageW_) * k - 1280 : float(imageH_) * k - 720);
}

void LookScreen::moveBy(float dx, float dy) {  // the picture follows, so the part that is shown goes the other way
    if (const float r = room(true); r > 0.5f) atX_ = std::clamp(atX_ - dx / r, 0.0f, 1.0f);
    if (const float r = room(false); r > 0.5f) atY_ = std::clamp(atY_ - dy / r, 0.0f, 1.0f);
}

void LookScreen::zoomTo(float zoom) {  // around the middle of the screen
    const float w = room(true) + 1280, h = room(false) + 720;
    const float cx = (atX_ * (w - 1280) + 640) / w, cy = (atY_ * (h - 720) + 360) / h;
    zoom_ = std::clamp(zoom, 1.0f, kMaxZoom);
    const float rx = room(true), ry = room(false);
    atX_ = rx > 0.5f ? std::clamp((cx * (rx + 1280) - 640) / rx, 0.0f, 1.0f) : 0.5f;
    atY_ = ry > 0.5f ? std::clamp((cy * (ry + 720) - 360) / ry, 0.0f, 1.0f) : 0.5f;
}

LookScreen::Action LookScreen::saveAdjust() {
    const PictureCut cut {int(std::lround(zoom_ * 100)), int(std::lround(atX_ * 1000)), int(std::lround(atY_ * 1000))};
    const std::string name = baseFolder_ + cutName(base_, cut);  // beside the picture it is from
    const std::string data = toJpeg(cropTo(source_, kHeroW, kHeroH, atX_, atY_, zoom_), 90);
    if (data.empty() || !fs::makeDirs("/config/HeliumNX/pictures") || !fs::writeFileAtomic(kPictures + name, data)) {
        error_ = tr("Could not save it on the SD card.");
        leaveAdjust();
        return Action::Redraw;
    }
    leaveAdjust();
    std::erase_if(own_, [](const std::string& n) { return n.compare(folderOf(n).size(), 4, "cut-") == 0; });
    own_.push_back(name);
    value() = name;
    moveTo(int(own_.size()));
    LOG("look: %s shows another part of its background", entry_.name.c_str());
    return Action::Changed;
}

void LookScreen::leaveAdjust() {
    if (mode_ == Mode::Adjust) mode_ = Mode::Pictures;
    source_ = {};
    opening_ = false;
    if (image_) oldImage_ = image_, oldUnused_ = false;
    image_ = 0;
}

LookScreen::Action LookScreen::handleAdjust(const Input& in) {
    if (in.touchBegan) touchActive_ = true, dragX_ = in.tx, dragY_ = in.ty;
    if (in.pinch) {
        zoomTo(zoom_ + 0.25f * float(in.pinch));
        dragX_ = in.tx, dragY_ = in.ty;
        return Action::Redraw;
    }
    if (touchActive_) {
        moveBy(in.tx - dragX_, in.ty - dragY_);
        dragX_ = in.tx, dragY_ = in.ty;
        if (in.touchEnded) touchActive_ = false;
        return Action::Redraw;
    }
    if (in.down & BtnB) {
        leaveAdjust();
        return Action::Redraw;
    }
    if (in.down & BtnA) return saveAdjust();
    if (in.down & BtnY) {
        zoom_ = 1;
        atX_ = fromGrid_ ? busiestX(source_, kHeroW, kHeroH) : 0.5f, atY_ = 0.5f;
        return Action::Redraw;
    }
    if (in.down & (BtnZR | BtnR | BtnZL | BtnL)) {
        zoomTo(zoom_ + ((in.down & (BtnZR | BtnR)) ? 0.1f : -0.1f));
        return Action::Redraw;
    }
    constexpr uint32_t kDirections = BtnLeft | BtnRight | BtnUp | BtnDown;
    if (const uint32_t way = in.down & kDirections) {
        const uint64_t now = p_.nowMs();
        steps_ = way == movedBy_ && now < moved_ + 250 ? std::min(steps_ + 1, 6) : 0;
        moved_ = now, movedBy_ = way;
        const float step = 16 + 8 * float(steps_);
        moveBy((way & BtnRight) ? step : (way & BtnLeft) ? -step : 0, (way & BtnDown) ? step : (way & BtnUp) ? -step : 0);
        return Action::Redraw;
    }
    return in.redraw ? Action::Redraw : Action::None;
}

void LookScreen::drawAdjust(NVGcontext* vg) {
    const float w = room(true) + 1280, h = room(false) + 720;
    ui::fillImageAt(vg, image_, {0, 0, 1280, 720}, 0, {-atX_ * (w - 1280), -atY_ * (h - 720), w, h});
    // As the home screen has it, so that it is clear what stays visible.
    const auto shade = [&](float x0, float y0, float x1, float y1, float from) {
        nvgBeginPath(vg);
        nvgRect(vg, 0, 0, 1280, 720);
        nvgFillPaint(vg, nvgLinearGradient(vg, x0, y0, x1, y1, theme::shade(from), theme::shade(0)));
        nvgFill(vg);
    };
    shade(0, 0, 640, 0, 0.6f), shade(0, 720, 0, 480, 0.9f), shade(0, 0, 0, 130, 0.6f);
    ui::drawTitle(vg, tr("Adjust the background"), theme::kMargin);
    ui::drawLogo(vg, icons_, p_, entry_, theme::kMargin, 268, 520, 172);
    const bool across = room(true) > 0.5f, down = room(false) > 0.5f;
    const std::string how = across && down ? tr("Move the picture with the stick or your finger.")
                            : across       ? tr("Move the picture left or right, or zoom in.")
                            : down         ? tr("Move the picture up or down, or zoom in.")
                                           : tr("It fits as it is. Zoom in to pick a part.");
    ui::text(vg, theme::kMargin, 622, how, 18, theme::kMedium, theme::white());
    char zoom[16];
    std::snprintf(zoom, sizeof zoom, "%d%%", int(std::lround(zoom_ * 100)));
    ui::text(vg, theme::kRight, 622, zoom, 20, theme::kSemiBold, theme::white(), NVG_ALIGN_RIGHT);
    float left = ui::drawHintLeft(vg, theme::kMargin, "B", tr("Cancel"));
    left = ui::drawHintLeft(vg, left, "ZL", tr("Smaller"));
    left = ui::drawHintLeft(vg, left, "ZR", tr("Larger"));
    ui::drawHintLeft(vg, left, "Y", tr("Start over"));
    ui::drawHint(vg, theme::kRight, "A", tr("Save"));
}

LookScreen::Action LookScreen::poll(NVGcontext* vg) {
    Action result = Action::None;
    if (oldImage_ && oldUnused_) nvgDeleteImage(vg, oldImage_), oldImage_ = 0;
    if (grid_.gameCount() != games_.size()) {
        games_ = grid_.games();
        if (toFirstGame_) gameFocus_ = 1;
        toFirstGame_ = false;
        result = Action::Redraw;
    }
    const AtEnd atEnd;  // pictures only this page shows
    bool whole = false;
    if (Pixels got; grid_.takeSource(got, whole)) {
        opening_ = false;
        result = Action::Redraw;
        if (got.empty()) error_ = got.noMemory ? tr(kNoMemory) : tr("Could not open that picture.");
        else {
            source_ = std::move(got);
            const Pixels small = fitInto(source_, 2560, 1440);
            image_ = small.empty() ? 0 : nvgCreateImageRGBA(vg, small.w, small.h, kImageComesAndGoes, small.rgba.data());
            imageW_ = small.w, imageH_ = small.h;
            const bool known = ownStart_ && (whole || !fromGrid_);
            zoom_ = known ? float(startCut_.zoom) / 100 : 1;
            atX_ = known ? float(startCut_.x) / 1000 : whole ? busiestX(source_, kHeroW, kHeroH) : 0.5f;
            atY_ = known ? float(startCut_.y) / 1000 : 0.5f;
            if (image_) mode_ = Mode::Adjust, touchActive_ = false;
            else error_ = tr(kNoMemory);
        }
    }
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
            image = nvgCreateImageMem(vg, kImageComesAndGoes, const_cast<unsigned char*>(t.data.data()), int(t.data.size()));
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
        error_ = grid_.noMemory() ? tr(kNoMemory) : tr("Could not download that picture.");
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
    if (mode_ == Mode::Adjust) return handleAdjust(in);
    if (mode_ == Mode::Games) return handleGames(in);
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
        for (size_t i = 0; i < tabs_.size(); ++i)
            if (tabs_[i].has(in.tx, in.ty)) {
                openPart(parts()[i]);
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
        mode_ = Mode::Games;
        gameFocus_ = 1, gameTop_ = 0;
        for (size_t i = 0; i < games_.size(); ++i)
            if (games_[i].id == game_.id) moveInGames(int(i) + 1);
        return Action::Redraw;
    }
    if ((in.down & BtnZR) && part_ == Part::Background) {
        if (!opening_) startAdjust();
        return Action::Redraw;
    }
    if (in.down & (BtnL | BtnR)) {
        const std::vector<Part> all = parts();
        const size_t at = size_t(std::find(all.begin(), all.end(), part_) - all.begin());
        openPart(all[(at + ((in.down & BtnR) ? 1 : all.size() - 1)) % all.size()]);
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
    if (downloading_) return tr("Downloading the picture\xE2\x80\xA6");
    if (opening_) return tr("Getting the whole picture\xE2\x80\xA6");
    using S = SteamGrid::State;
    if (mode_ == Mode::Games && grid_.state() == S::Ready) return tr("Which game is it? Its artwork is used for this app.");
    switch (grid_.state()) {
        case S::Working: return tr("Looking for \xE2\x80\x9C") + term_ + tr("\xE2\x80\x9D on SteamGridDB\xE2\x80\xA6");
        case S::Ready: {
            const std::string all = std::to_string(found_.size()) + (found_.size() == 1 ? tr(" picture") : tr(" pictures")) + tr(" from SteamGridDB");
            const int i = focus_ - 1 - int(own_.size());
            if (i < 0 || i >= int(found_.size())) return all + tr(" for \xE2\x80\x9C") + grid_.gameName() + tr("\xE2\x80\x9D.");
            const GridPicture& g = found_[size_t(i)];
            return all + tr(". This one is for ") + g.game + ".";
        }
        case S::NoKey: return tr("No SteamGridDB key yet. Type yours in under Settings > Look.");
        case S::Offline: return http::noAnswer(tr("SteamGridDB did not answer. Is the console online?"));
        case S::BadKey: return tr("SteamGridDB did not accept the key. Change it under Settings > Look.");
        case S::NotFound: return tr("SteamGridDB has nothing for \xE2\x80\x9C") + term_ + tr("\xE2\x80\x9D. Press Y to pick the game yourself.");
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
            if (const std::string path = part_ == Part::Card ? ui::artOf(p_, entry_, ArtKind::Hero) : ui::foundArtOf(entry_, kKinds[int(part_)]); !path.empty()) {
                IconSource src;
                src.realPath = path;
                icon = icons_.get(path, src, int(r.w), int(r.h), logo ? Fit::Logo : Fit::Crop);
            }
        }
        note = part_ == Part::Icon ? tr("Its own") : part_ == Part::Card ? tr("Same as the background") : tr("Automatic");
    } else if (cell <= int(own_.size())) {
        const std::string& name = own_[size_t(cell - 1)];
        IconSource src;
        src.realPath = p_.sdRoot() + "/config/HeliumNX/pictures/" + name;
        icon = icons_.get("thumb:" + name, src, int(r.w), int(r.h), logo ? Fit::Logo : Fit::Crop);
        if (icon.failed) note = tr("Cannot be read");
    } else if (const auto it = thumbs_.find(found_[size_t(cell - 1 - int(own_.size()))].key()); it != thumbs_.end()) {
        drawn_.insert(it->first);
        icon.image = it->second;
        if (icon.image) nvgImageSize(vg, icon.image, &icon.w, &icon.h);
        else note = tr("No preview");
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
    if (const std::string path = ui::artOf(p_, entry_, part_ == Part::Card ? ArtKind::Card : ArtKind::Hero); !path.empty()) {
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
    ui::text(vg, x, y + kPreviewH + 306, tr("Your own: /config/HeliumNX/pictures/") + folder().substr(0, folder().size() - 1), 15, theme::kMedium, theme::muted(), NVG_ALIGN_LEFT, kLeft - x - 8);
}

void LookScreen::draw(NVGcontext* vg, uint64_t now) {
    if (oldImage_) oldUnused_ = true;  // this frame does without it
    if (mode_ == Mode::Adjust) return drawAdjust(vg);
    ui::drawBackdrop(vg, ui::Behind::Page, now);
    const ui::EnterScope enter(vg, 90);
    ui::drawTitle(vg, tr("Artwork and icon"), theme::kMargin);
    static constexpr const char* kNames[] = {"Background", "Cover", "Logo", "Icon", "Stage card"};
    float x = kLeft;
    tabs_.clear();
    for (const Part part : parts()) {
        const bool on = part_ == part;
        const float w = ui::text(vg, x, ui::kTitleCy + 3, tr(kNames[int(part)]), 20, theme::kSemiBold, theme::white(on ? 1 : 0.6f));
        if (on) ui::fillRound(vg, x, ui::kTitleCy + 20, w, 3, 1.5f, theme::white());
        tabs_.push_back({x - 15, 24, w + 30, 52});
        x += w + 30;
    }
    drawPreview(vg);
    ui::text(vg, kLeft, 112, statusLine(), 17, theme::kMedium, theme::white(0.85f), NVG_ALIGN_LEFT, kWidth);
    drawn_.clear();
    if (mode_ == Mode::Games) {
        drawGames(vg);
        ui::drawHintLeft(vg, theme::kMargin, "B", tr("Back to the pictures"));
        ui::drawHint(vg, theme::kRight, "A", tr("Select"));
        return;
    }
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

    float left = ui::drawHintLeft(vg, theme::kMargin, "B", tr("Back"));
    left = ui::drawHintLeft(vg, left, "Y", tr("Which game"));
    left = ui::drawHintLeft(vg, left, "X", tr("Find it again"));
    left = ui::drawHintLeft(vg, left, "R", tr("Next kind"));
    left = ui::drawHintLeft(vg, left, "\xE2\x80\x93", tr("From your phone"));
    if (part_ == Part::Background) ui::drawHintLeft(vg, left, "ZR", tr("Adjust"));
    ui::drawHint(vg, theme::kRight, "A", tr("Use this"));
}

}  // namespace ltnx
