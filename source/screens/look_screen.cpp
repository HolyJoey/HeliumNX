#include "screens/look_screen.hpp"

#include <dirent.h>
#include <nanovg.h>

#include <algorithm>
#include <cmath>

#include "core/config.hpp"
#include "core/log.hpp"
#include "ui/anim.hpp"
#include "ui/chrome.hpp"
#include "ui/theme.hpp"
#include "ui/widgets.hpp"

namespace ltnx {
namespace {

constexpr float kLeft = 440;                          // right of the preview
constexpr float kSwatch = 32, kSwatchPitch = 37.6f;   // "Automatic" and 20 colours on one line
constexpr float kColourY = 158;
constexpr int kCols = 6, kRows = 3;
constexpr float kCellW = 116, kCellP = 131;
constexpr float kGridY = 254;
constexpr float kPreview = 300, kPreviewY = 158;

bool isPicture(const std::string& name) {
    std::string l = name;
    std::transform(l.begin(), l.end(), l.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return l.ends_with(".png") || l.ends_with(".jpg") || l.ends_with(".jpeg");
}

void ring(NVGcontext* vg, float x, float y, float w, float h) {
    nvgBeginPath(vg);
    nvgRect(vg, x - 5, y - 5, w + 10, h + 10);
    nvgStrokeColor(vg, theme::white());
    nvgStrokeWidth(vg, 4);
    nvgStroke(vg);
}

void label(NVGcontext* vg, float x, float y, const std::string& text) {
    nvgFontFace(vg, theme::kRegular);
    nvgFontSize(vg, 17);
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
    nvgFillColor(vg, theme::white());
    nvgText(vg, x, y, text.c_str(), nullptr);
}

}  // namespace

LookScreen::LookScreen(Platform& p, IconCache& icons) : p_(p), icons_(icons), grid_(p.sdRoot(), [&p] { p.setupWorkerThread(1); }) {}

void LookScreen::open(const AppEntry& e, const AppLook& look) {
    entry_ = e;
    look_ = look;
    error_.clear();
    own_.clear();
    if (DIR* d = opendir((p_.sdRoot() + "/config/TilesNX/pictures").c_str())) {
        while (const dirent* f = readdir(d))
            if (isPlainFileName(f->d_name) && isPicture(f->d_name) &&
                (!std::string_view(f->d_name).starts_with("sgdb-") || look.picture == f->d_name))  // not those of other apps
                own_.emplace_back(f->d_name);
        closedir(d);
    }
    std::sort(own_.begin(), own_.end());
    colour_ = 0;
    const auto& colours = backgroundColours();
    for (size_t i = 0; i < colours.size(); ++i)
        if (colours[i] == look.colour) colour_ = int(i) + 1;
    row_ = 1;
    focus_ = top_ = 0;
    for (int i = 0; i < count(); ++i)
        if (isCurrent(i)) moveTo(i);
    touchActive_ = downloading_ = false;
    search(e.name);
}

void LookScreen::search(const std::string& name) {
    term_ = name;
    found_.clear();
    error_.clear();
    downloading_ = false;
    grid_.search(name);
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
    if (cell == 0) return look_.picture.empty();
    cell -= 1;
    return cell < int(own_.size()) && own_[size_t(cell)] == look_.picture;
}

LookScreen::Action LookScreen::pick(int cell) {
    error_.clear();
    if (cell > int(own_.size())) {  // from SteamGridDB: fetch it in full first
        downloading_ = true;
        grid_.download(found_[size_t(cell - 1 - int(own_.size()))]);
        return Action::Redraw;
    }
    look_.picture = cell == 0 ? std::string() : own_[size_t(cell - 1)];
    return Action::Changed;
}

LookScreen::Action LookScreen::pickColour(int index) {
    colour_ = index;
    look_.colour = index == 0 ? std::string() : backgroundColours()[size_t(index - 1)];
    return Action::Changed;
}

void LookScreen::moveTo(int cell) {
    focus_ = std::clamp(cell, 0, count() - 1);
    const int row = focus_ / kCols;
    top_ = std::clamp(top_, std::max(0, row - kRows + 1), row);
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
            look_.picture = name;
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
    if (in.touchBegan) {
        touchActive_ = true;
        dragged_ = false;
        touchX0_ = in.tx;
        touchY0_ = in.ty;
        top0_ = top_;
    }
    if (touchActive_) {
        const float dy = touchY0_ - in.ty;
        if (std::fabs(dy) > 14 && touchY0_ > kGridY) dragged_ = true;
        if (dragged_) top_ = std::clamp(top0_ + int(std::lround(dy / kCellP)), 0, std::max(0, (count() - 1) / kCols - kRows + 1));
        if (!in.touchEnded) return dragged_ ? Action::Redraw : Action::None;
        touchActive_ = false;
        const float x = in.tx - kLeft;
        if (dragged_ || x < 0) return Action::Redraw;
        if (in.ty >= kColourY - 6 && in.ty < kColourY + kSwatch + 6) {
            const int i = int(x / kSwatchPitch);
            if (i <= int(backgroundColours().size())) {
                row_ = 0;
                return pickColour(i);
            }
        }
        const int col = int(x / kCellP), row = int((in.ty - kGridY) / kCellP);
        const int cell = (top_ + row) * kCols + col;
        if (in.ty < kGridY || col >= kCols || row >= kRows || cell >= count()) return Action::Redraw;
        row_ = 1;
        focus_ = cell;
        return pick(cell);
    }

    if (in.down & BtnB) return Action::Back;
    if (in.down & BtnY) {
        std::string text;
        if (p_.keyboard("Name to look for on SteamGridDB", term_, 64, text) && !text.empty()) search(text);
        return Action::Redraw;
    }
    if (in.down & BtnA) return row_ == 0 ? pickColour(colour_) : pick(focus_);
    const int dx = (in.down & BtnRight) ? 1 : (in.down & BtnLeft) ? -1 : 0;
    const int dy = (in.down & BtnDown) ? 1 : (in.down & BtnUp) ? -1 : 0;
    if (row_ == 0) {
        if (dx) colour_ = std::clamp(colour_ + dx, 0, int(backgroundColours().size()));
        if (dy > 0) row_ = 1;
    } else if (dy < 0 && focus_ < kCols) {
        row_ = 0;
    } else if (dx || dy) {
        if (dy <= 0 || focus_ / kCols < (count() - 1) / kCols) moveTo(focus_ + dx + dy * kCols);
    }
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
            if (row_ != 1 || i < 0 || i >= int(found_.size())) return all + " for \xE2\x80\x9C" + grid_.gameName() + "\xE2\x80\x9D.";
            const GridPicture& g = found_[size_t(i)];
            using K = GridPicture::Kind;
            const char* kind = g.kind == K::Icon ? "icon" : g.kind == K::Hero ? "wide art" : g.kind == K::Logo ? "logo"
                               : g.width == g.height ? "square" : g.width < g.height ? "poster" : "banner";
            return all + ". This one: " + kind + ", " + g.game + ".";
        }
        case S::NoKey: return "No SteamGridDB key yet. Put yours in /config/TilesNX/steamgriddb.txt on the SD card.";
        case S::Offline: return "SteamGridDB did not answer. Is the console online?";
        case S::BadKey: return "SteamGridDB did not accept the key.";
        case S::NotFound: return "SteamGridDB has nothing for \xE2\x80\x9C" + term_ + "\xE2\x80\x9D. Press Y to try another name.";
        case S::Idle: break;
    }
    return {};
}

void LookScreen::drawColours(NVGcontext* vg) {
    label(vg, kLeft, kColourY - 22, "Colour");
    const auto& colours = backgroundColours();
    for (int i = 0; i <= int(colours.size()); ++i) {
        const float x = kLeft + float(i) * kSwatchPitch;
        uint8_t r = 0, g = 0, b = 0;
        nvgBeginPath(vg);
        nvgRect(vg, x, kColourY, kSwatch, kSwatch);
        if (i > 0) parseHexColour(colours[size_t(i - 1)], r, g, b);
        nvgFillColor(vg, i == 0 ? nvgRGBAf(1, 1, 1, 0.12f) : nvgRGB(r, g, b));
        nvgFill(vg);
        nvgStrokeColor(vg, nvgRGBAf(1, 1, 1, 0.5f));
        nvgStrokeWidth(vg, 1);
        nvgStroke(vg);
        if (i == 0) {
            nvgFontFace(vg, theme::kRegular);
            nvgFontSize(vg, 13);
            nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
            nvgFillColor(vg, theme::white());
            nvgText(vg, x + kSwatch / 2, kColourY + kSwatch / 2, "Auto", nullptr);
        }
        const bool chosen = i == 0 ? look_.colour.empty() : colours[size_t(i - 1)] == look_.colour;
        if (chosen) {  // a bar under the one in use
            nvgBeginPath(vg);
            nvgRect(vg, x, kColourY + kSwatch + 5, kSwatch, 3);
            nvgFillColor(vg, theme::highlight());
            nvgFill(vg);
        }
        if (row_ == 0 && i == colour_) ring(vg, x + 2, kColourY + 2, kSwatch - 4, kSwatch - 4);
    }
}

void LookScreen::drawCell(NVGcontext* vg, int cell, float x, float y) {
    int image = 0;
    bool failed = false;
    float imageX = x, imageY = y, imageW = kCellW, imageH = kCellW;
    if (cell == 0) {
        IconSource src;
        if (ui::ownIconSource(p_, entry_, src)) image = icons_.get(entryKey(entry_), src, 148).image;
    } else if (cell <= int(own_.size())) {
        const std::string& name = own_[size_t(cell - 1)];
        IconSource src;
        src.realPath = p_.sdRoot() + "/config/TilesNX/pictures/" + name;
        image = icons_.get("picture:" + name, src, 148).image;
    } else if (const GridPicture& g = found_[size_t(cell - 1 - int(own_.size()))]; thumbs_.contains(g.key())) {
        const auto it = thumbs_.find(g.key());
        drawn_.insert(g.key());
        image = it->second;
        failed = !image;
        if (int w = 0, h = 0; image && (nvgImageSize(vg, image, &w, &h), w > 0 && h > 0)) {  // the middle, as on a tile; logos whole
            const float scale = kCellW / float(g.kind == GridPicture::Kind::Logo ? std::max(w, h) : std::min(w, h));
            imageW = float(w) * scale, imageH = float(h) * scale;
            imageX = x + (kCellW - imageW) / 2, imageY = y + (kCellW - imageH) / 2;
        }
    }
    nvgBeginPath(vg);
    nvgRect(vg, x, y, kCellW, kCellW);
    nvgFillColor(vg, imageW < kCellW || imageH < kCellW ? nvgRGB(0, 0, 0) : nvgRGBAf(1, 1, 1, 0.12f));
    nvgFill(vg);
    if (image) {
        const float x0 = std::max(x, imageX), y0 = std::max(y, imageY);
        nvgBeginPath(vg);
        nvgRect(vg, x0, y0, std::min(kCellW, imageW), std::min(kCellW, imageH));
        nvgFillPaint(vg, nvgImagePattern(vg, imageX, imageY, imageW, imageH, 0, image, 1));
        nvgFill(vg);
    }
    if (cell == 0) {
        nvgBeginPath(vg);
        nvgRect(vg, x, y + kCellW - 24, kCellW, 24);
        nvgFillColor(vg, nvgRGBAf(0, 0, 0, 0.65f));
        nvgFill(vg);
    }
    if (cell == 0 || failed) {
        nvgFontFace(vg, theme::kRegular);
        nvgFontSize(vg, 14);
        nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, theme::white());
        nvgText(vg, x + kCellW / 2, failed ? y + kCellW / 2 : y + kCellW - 12, failed ? "No preview" : "Own icon", nullptr);
    }
    if (isCurrent(cell)) {  // a corner tick, as on a selected tile
        nvgBeginPath(vg);
        nvgMoveTo(vg, x + kCellW - 34, y), nvgLineTo(vg, x + kCellW, y), nvgLineTo(vg, x + kCellW, y + 34);
        nvgClosePath(vg);
        nvgFillColor(vg, theme::highlight());
        nvgFill(vg);
        nvgBeginPath(vg);
        nvgMoveTo(vg, x + kCellW - 17, y + 9), nvgLineTo(vg, x + kCellW - 12, y + 14), nvgLineTo(vg, x + kCellW - 4, y + 4);
        nvgStrokeColor(vg, theme::deep());
        nvgStrokeWidth(vg, 2.5f);
        nvgStroke(vg);
    }
}

void LookScreen::draw(NVGcontext* vg) {
    ui::drawBackground(vg);
    const ui::EnterScope enter(vg, 90);
    ui::drawTitle(vg, "Tile picture");

    // The tile as it will be.
    const auto [icon, colour] = ui::lookOf(icons_, p_, entry_, 256);
    const float px = theme::kMarginLeft;
    nvgBeginPath(vg);
    nvgRect(vg, px, kPreviewY, kPreview, kPreview);
    nvgFillColor(vg, colour);
    nvgFill(vg);
    if (icon.image) {
        nvgBeginPath(vg);
        nvgRect(vg, px, kPreviewY, kPreview, kPreview);
        nvgFillPaint(vg, nvgImagePattern(vg, px, kPreviewY, kPreview, kPreview, 0, icon.image, 1));
        nvgFill(vg);
    }
    nvgFontFace(vg, theme::kLight);
    nvgFontSize(vg, 26);
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
    nvgFillColor(vg, theme::white());
    nvgText(vg, px, kPreviewY + kPreview + 28, ui::fitText(vg, entry_.name, kPreview).c_str(), nullptr);
    nvgFontFace(vg, theme::kRegular);
    nvgFontSize(vg, 15);
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_TOP);
    nvgTextLineHeight(vg, 1.35f);
    nvgTextBox(vg, px, kPreviewY + kPreview + 54, kPreview,
               "The colour shows beside the picture on wide tiles and behind play time. Your own .png and .jpg pictures go in "
               "/config/TilesNX/pictures.",
               nullptr);
    nvgTextLineHeight(vg, 1);

    drawColours(vg);
    drawn_.clear();
    nvgFontFace(vg, theme::kRegular);
    nvgFontSize(vg, 17);
    label(vg, kLeft, kGridY - 26, ui::fitText(vg, statusLine(), 1280 - theme::kMarginRight - kLeft));
    for (int row = 0; row < kRows; ++row)
        for (int col = 0; col < kCols; ++col) {
            const int cell = (top_ + row) * kCols + col;
            if (cell >= count()) break;
            const float x = kLeft + float(col) * kCellP, y = kGridY + float(row) * kCellP;
            drawCell(vg, cell, x, y);
            if (row_ == 1 && cell == focus_) ring(vg, x, y, kCellW, kCellW);
        }

    const float left = ui::drawHintLeft(vg, theme::kMarginLeft, "B", "Back");
    ui::drawHintLeft(vg, left + 28, "Y", "Search another name");
    ui::drawHint(vg, 1280 - theme::kMarginRight, "A", "Pick");
}

}  // namespace ltnx
