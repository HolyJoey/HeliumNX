// All groups of the Start screen at once, to jump to one or to change their order.
#include <nanovg.h>

#include <algorithm>
#include <cmath>

#include "screens/start_screen.hpp"
#include "ui/chrome.hpp"
#include "ui/theme.hpp"
#include "ui/widgets.hpp"

namespace ltnx {
namespace {
constexpr float kW = 1280;
constexpr float kAreaTop = 128, kAreaBottom = 650;
constexpr float kAreaW = kW - 2 * theme::kMarginLeft;
constexpr float kNameH = 30, kRowGap = 26, kColGap = 32;
constexpr float kMinBoxW = 110;  // room for a name
constexpr float kGridTopY = 118 + kGroupHeader;  // as in start_screen.cpp
constexpr float kGridH = float(kGridRows) * kPitch - kGap;
}  // namespace

// Rows of groups, as large as fits without scrolling.
void StartScreen::layoutZoom() {
    for (zoomScale_ = 0.6f; zoomScale_ > 0.06f; zoomScale_ -= 0.02f) {
        zoomBoxes_.clear();
        const float h = kNameH + kGridH * zoomScale_;
        float x = theme::kMarginLeft, y = kAreaTop, widest = 0;
        for (size_t i = 0; i < groups_.size(); ++i) {
            const float w = std::max(kMinBoxW, groups_[i].w * zoomScale_);
            widest = std::max(widest, w);
            if (x > theme::kMarginLeft && x + w > theme::kMarginLeft + kAreaW) {
                x = theme::kMarginLeft;
                y += h + kRowGap;
            }
            zoomBoxes_.push_back({int(i), {x, y, w, h}});
            x += w + kColGap;
        }
        if (widest <= kAreaW && y + h <= kAreaBottom) break;
    }
    zoomFocus_ = std::clamp(zoomFocus_, 0, std::max(0, int(zoomBoxes_.size()) - 1));
}

void StartScreen::openZoom(uint64_t now) {
    zoom_ = true;
    zoomHeld_ = bar_ = false;
    touchActive_ = dragging_ = false;
    pressed_ = -1;
    status_.clear();
    zoomFocus_ = 0;
    if (!tiles_.empty())
        for (size_t i = 0; i < groups_.size(); ++i)
            if (groups_[i].index == tiles_[size_t(sel_)].group) zoomFocus_ = int(i);
    layoutZoom();
    if (settings_.motion) zoomAnim_.animate(0, 1, now, 220);
    else zoomAnim_.set(1);
}

// Back to the tiles, at the focused group.
void StartScreen::closeZoom(uint64_t now) {
    zoom_ = zoomHeld_ = false;
    touchActive_ = dragging_ = false;
    if (zoomBoxes_.empty()) return;
    const GroupBox& g = groups_[size_t(zoomBoxes_[size_t(zoomFocus_)].group)];
    if (!tiles_.empty() && tiles_[size_t(sel_)].group == g.index) return;  // it was already there
    for (size_t i = 0; i < tiles_.size(); ++i)
        if (tiles_[i].group == g.index) {
            sel_ = int(i);
            break;
        }
    scrollTo(g.x - kStripPad, now, false);
}

int StartScreen::zoomHit(float x, float y) const {
    for (size_t i = 0; i < zoomBoxes_.size(); ++i) {
        const Rect& r = zoomBoxes_[i].rect;
        if (x >= r.x - 8 && x < r.x + r.w + 8 && y >= r.y - 8 && y < r.y + r.h + 8) return int(i);
    }
    return -1;
}

// Moves the focused group to the place of box `to`.
void StartScreen::moveZoomed(int to) {
    if (to < 0 || to >= int(zoomBoxes_.size()) || to == zoomFocus_) return;
    const int fromGroup = groups_[size_t(zoomBoxes_[size_t(zoomFocus_)].group)].index;
    const int toGroup = groups_[size_t(zoomBoxes_[size_t(to)].group)].index;
    moveGroup(layout_, fromGroup, toGroup);
    refresh();
    zoomFocus_ = to;
    layoutZoom();
}

StartScreen::Action StartScreen::handleZoom(const Input& in, uint64_t now) {
    const Action result = in.redraw ? Action::Redraw : Action::None;
    if (zoomBoxes_.empty() || (!zoomHeld_ && ((in.down & (BtnB | BtnStickR | BtnPlus)) || in.pinch > 0))) {
        closeZoom(now);
        return Action::Redraw;
    }

    // Touch: tap a group to go there, drag it onto another to move it.
    if (in.touchBegan) {
        touchActive_ = true;
        dragging_ = false;
        touchX0_ = dragX_ = in.tx;
        touchY0_ = dragY_ = in.ty;
        pressed_ = zoomHit(in.tx, in.ty);
        if (pressed_ >= 0 && !zoomHeld_) zoomFocus_ = pressed_;
        return Action::Redraw;
    }
    if (touchActive_) {
        dragX_ = in.tx;
        dragY_ = in.ty;
        if (std::hypot(in.tx - touchX0_, in.ty - touchY0_) > 14) dragging_ = true;
        if (!in.touchEnded) return Action::Redraw;
        touchActive_ = false;
        const int hit = zoomHit(in.tx, in.ty);
        const bool dragged = dragging_;
        dragging_ = false;
        if (zoomHeld_ || pressed_ < 0) return Action::Redraw;
        if (!dragged) {
            closeZoom(now);
            return Action::Redraw;
        }
        if (hit < 0 || hit == pressed_) return Action::Redraw;
        moveZoomed(hit);
        return Action::LayoutChanged;
    }

    if (zoomHeld_ && (in.down & BtnB)) {  // cancel: everything back as it was
        const std::string name = groups_[size_t(zoomBoxes_[size_t(zoomFocus_)].group)].name;
        layout_ = zoomBefore_;
        zoomHeld_ = false;
        refresh();
        layoutZoom();
        for (size_t i = 0; i < zoomBoxes_.size(); ++i)
            if (groups_[size_t(zoomBoxes_[i].group)].name == name) zoomFocus_ = int(i);
        return Action::Redraw;
    }
    if (in.down & BtnA) {
        zoomHeld_ = !zoomHeld_;
        if (!zoomHeld_) return Action::LayoutChanged;
        zoomBefore_ = layout_;
        return Action::Redraw;
    }
    if ((in.down & BtnY) && !zoomHeld_) {
        std::string& name = layout_.groups[size_t(groups_[size_t(zoomBoxes_[size_t(zoomFocus_)].group)].index)].name;
        std::string text;
        if (!p_.keyboard("Group name", name, 24, text) || text.empty() || text == name) return Action::Redraw;
        name = text;
        refresh();
        layoutZoom();
        return Action::LayoutChanged;
    }
    int to = zoomFocus_;
    if (in.down & (BtnLeft | BtnZL)) --to;
    else if (in.down & (BtnRight | BtnZR)) ++to;
    else if (in.down & (BtnUp | BtnDown)) {
        std::vector<Rect> rects;
        rects.reserve(zoomBoxes_.size());
        for (const auto& b : zoomBoxes_) rects.push_back(b.rect);
        if (const int next = moveFocus(rects, zoomFocus_, 0, (in.down & BtnDown) ? 1 : -1); next >= 0) to = next;
    }
    to = std::clamp(to, 0, int(zoomBoxes_.size()) - 1);
    if (to == zoomFocus_) return result;
    if (zoomHeld_) moveZoomed(to);
    else zoomFocus_ = to;
    return Action::Redraw;
}

void StartScreen::drawZoomTile(NVGcontext* vg, const Tile& t, float x, float y, float k) {
    const AppEntry& e = catalog_[size_t(t.entry)];
    const float w = t.rect.w * k, h = t.rect.h * k, side = std::min(w, h);
    const bool builtin = e.kind == AppEntry::Kind::Builtin;
    const ui::EntryLook look = builtin ? ui::EntryLook {{}, ui::builtinColor(e.nroPath)} : ui::lookOf(icons_, p_, e, 70);
    nvgBeginPath(vg);
    nvgRect(vg, x, y, w, h);
    nvgFillColor(vg, look.colour);
    nvgFill(vg);
    if (builtin) {
        ui::drawSymbol(vg, ui::builtinSymbol(e.nroPath), x + w / 2, y + h / 2, side * 0.6f, theme::white());
    } else if (look.icon.image) {
        const float ix = x + (w - side) / 2;
        nvgBeginPath(vg);
        nvgRect(vg, ix, y, side, side);
        nvgFillPaint(vg, nvgImagePattern(vg, ix, y, side, side, 0, look.icon.image, 1));
        nvgFill(vg);
    }
}

void StartScreen::drawZoom(NVGcontext* vg, uint64_t now) {
    const bool dragGroup = touchActive_ && dragging_ && pressed_ >= 0 && !zoomHeld_;
    const int over = dragGroup ? zoomHit(dragX_, dragY_) : -1;
    nvgSave(vg);
    const float v = zoomAnim_.value(now), grow = 1 + (1 - v) * 0.25f;  // the tiles shrink into place
    nvgTranslate(vg, kW / 2, 390);
    nvgScale(vg, grow, grow);
    nvgTranslate(vg, -kW / 2, -390);
    for (size_t i = 0; i < zoomBoxes_.size(); ++i) {
        const GroupBox& g = groups_[size_t(zoomBoxes_[i].group)];
        Rect r = zoomBoxes_[i].rect;
        const bool focused = int(i) == zoomFocus_;
        const bool lifted = dragGroup && int(i) == pressed_;
        if (lifted) r.x += dragX_ - touchX0_, r.y += dragY_ - touchY0_;
        nvgGlobalAlpha(vg, v * (lifted ? 0.85f : zoomHeld_ && !focused ? 0.6f : 1.0f));
        if (focused || int(i) == over) {
            nvgBeginPath(vg);
            nvgRect(vg, r.x - 9, r.y - 7, r.w + 18, r.h + 16);
            nvgFillColor(vg, nvgRGBAf(1, 1, 1, 0.16f));
            nvgFill(vg);
            nvgStrokeColor(vg, zoomHeld_ || int(i) == over ? theme::highlight() : theme::white());
            nvgStrokeWidth(vg, zoomHeld_ ? 6 : 3);
            nvgStroke(vg);
        }
        nvgFontFace(vg, theme::kRegular);
        nvgFontSize(vg, 17);
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, theme::white());
        nvgText(vg, r.x, r.y + 11, ui::fitText(vg, g.name, r.w).c_str(), nullptr);
        for (const auto& t : tiles_)
            if (t.group == g.index)
                drawZoomTile(vg, t, r.x + (t.rect.x - g.x) * zoomScale_, r.y + kNameH + (t.rect.y - kGridTopY) * zoomScale_, zoomScale_);
    }
    nvgRestore(vg);

    ui::drawHintLeft(vg, theme::kMarginLeft, "B", zoomHeld_ ? "Cancel" : "Back");
    const float right = ui::drawHint(vg, kW - theme::kMarginRight, "A", zoomHeld_ ? "Put down" : "Move group");
    if (!zoomHeld_) ui::drawHint(vg, right - 28, "Y", "Group name");
}

}  // namespace ltnx
