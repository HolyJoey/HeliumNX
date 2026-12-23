// Edit mode of the Start screen: move, resize, remove and add tiles, name groups.
// It always works on the user's own layout, whatever order Start is shown in.
#include <nanovg.h>

#include <algorithm>
#include <cmath>

#include "core/log.hpp"
#include "screens/start_screen.hpp"
#include "ui/chrome.hpp"
#include "ui/theme.hpp"
#include "ui/widgets.hpp"

namespace ltnx {
namespace {
constexpr float kW = 1280;
constexpr float kNameTop = 112, kNameBottom = 150;  // the group names
constexpr float kDisc = 17;  // radius of the corner buttons
constexpr float kDiscHit = 26;
}  // namespace

void StartScreen::openEdit(uint64_t now) {
    edit_ = true;
    held_ = false;
    bar_ = false;
    status_.clear();
    refresh();
    if (!tiles_.empty()) ensureVisible(sel_, now);
    LOG("start: edit mode");
}

void StartScreen::closeEdit(uint64_t now) {
    edit_ = held_ = false;
    refresh();
    scrollTo(scrollAnim_.to, now, true);
    if (!tiles_.empty()) ensureVisible(sel_, now);
}

void StartScreen::selectAt(TilePos pos, uint64_t now) {
    for (size_t i = 0; i < tiles_.size(); ++i)
        if (tiles_[i].group == pos.group && tiles_[i].index == pos.index) sel_ = int(i);
    if (!tiles_.empty()) ensureVisible(sel_, now);
}

void StartScreen::moveSelected(TilePos to, uint64_t now) {
    const Tile& t = tiles_[size_t(sel_)];
    const TilePos at = moveTile(layout_, {t.group, t.index}, to);
    relayout();
    selectAt(at, now);
}

// Where a tile dropped at this screen position goes. False: nowhere.
bool StartScreen::dropAt(float x, float y, TilePos& to) const {
    const int hit = hitTest(x, y);
    if (hit >= 0) {
        to = {tiles_[size_t(hit)].group, tiles_[size_t(hit)].index};
        return hit != pressed_;
    }
    const float sx = x + scrollAnim_.to;
    if (groups_.empty()) return false;
    if (sx > groups_.back().x + groups_.back().w + kGroupGap / 2) {
        to = {int(layout_.groups.size()), 0};  // a new group at the end
        return true;
    }
    for (const auto& g : groups_)
        if (sx >= g.x - kGroupGap / 2 && sx < g.x + g.w + kGroupGap / 2) {
            to = {g.index, int(layout_.groups[size_t(g.index)].tiles.size())};  // the end of this group
            return true;
        }
    return false;
}

int StartScreen::editHit(float x, float y) const {
    auto near = [&](float cx, float cy) { return std::hypot(x - cx, y - cy) <= kDiscHit; };
    if (!tiles_.empty()) {
        const Rect& r = tiles_[size_t(sel_)].rect;
        const float rx = r.x + r.w - scrollAnim_.to;
        if (near(rx, r.y)) return 1;
        if (near(rx, r.y + r.h)) return 2;
    }
    const float sx = x + scrollAnim_.to;
    if (sx >= addRect_.x && sx < addRect_.x + addRect_.w && y >= addRect_.y && y < addRect_.y + addRect_.h) return 3;
    return groupNameAt(x, y) >= 0 ? 4 : 0;
}

int StartScreen::groupNameAt(float x, float y) const {
    const float sx = x + scrollAnim_.to;
    if (y < kNameTop || y >= kNameBottom) return -1;
    for (size_t i = 0; i < groups_.size(); ++i)
        if (sx >= groups_[i].x && sx < groups_[i].x + groups_[i].w) return int(i);
    return -1;
}

bool StartScreen::askGroupName(int group) {
    std::string& name = layout_.groups[size_t(group)].name;
    std::string text;
    if (!p_.keyboard("Group name (empty: no name)", name, 24, text) || text == name) return false;
    name = text;
    refresh();
    return true;
}

void StartScreen::nameNewGroup() {
    const int group = tiles_[size_t(sel_)].group;
    const TileGroup& g = layout_.groups[size_t(group)];
    const bool wasAlone = heldLayout_.groups[size_t(heldFrom_.group)].tiles.size() == 1;
    if (g.name.empty() && g.tiles.size() == 1 && !wasAlone) askGroupName(group);
}

StartScreen::Action StartScreen::handleEdit(const Input& in, uint64_t now) {
    Action result = in.redraw ? Action::Redraw : Action::None;
    if ((in.down || in.touchBegan) && !status_.empty()) {
        status_.clear();
        result = Action::Redraw;
    }
    auto resize = [&] {
        const Tile& t = tiles_[size_t(sel_)];
        const TilePos at {t.group, t.index};
        TileSize& size = layout_.groups[size_t(at.group)].tiles[size_t(at.index)].size;
        size = nextTileSize(size);
        relayout();
        selectAt(at, now);
        return Action::LayoutChanged;
    };
    auto remove = [&] {
        const TilePos at {tiles_[size_t(sel_)].group, tiles_[size_t(sel_)].index};
        status_ = "Removed " + catalog_[size_t(tiles_[size_t(sel_)].entry)].name + ". Add tiles brings it back.";
        auto& groups = layout_.groups;
        auto& tiles = groups[size_t(at.group)].tiles;
        tiles.erase(tiles.begin() + at.index);
        if (tiles.empty()) groups.erase(groups.begin() + at.group);
        relayout();
        if (!tiles_.empty()) ensureVisible(sel_, now);
        return Action::LayoutChanged;
    };

    // Touch: tap a tile to select it, drag it to move it, drag beside tiles to scroll.
    if (in.touchBegan) {
        touchActive_ = true;
        dragging_ = false;
        touchX0_ = dragX_ = in.tx;
        touchY0_ = dragY_ = in.ty;
        scroll0_ = scrollAnim_.value(now);
        scrollAnim_.set(scroll0_);
        const bool wasHeld = held_;
        held_ = false;
        editPress_ = editHit(in.tx, in.ty);
        pressed_ = editPress_ ? -1 : hitTest(in.tx, in.ty);
        if (pressed_ >= 0) sel_ = pressed_;
        return wasHeld ? Action::LayoutChanged : Action::Redraw;  // a tile held with A is put down
    }
    if (touchActive_) {
        dragX_ = in.tx;
        dragY_ = in.ty;
        if (!dragging_ && (std::fabs(in.tx - touchX0_) > 12 || std::fabs(in.ty - touchY0_) > 12)) dragging_ = true;
        if (dragging_ && pressed_ < 0) scrollTo(scroll0_ - (in.tx - touchX0_), now, false);
        if (dragging_ && pressed_ >= 0 && in.touching) {  // near an edge: scroll along
            const float step = in.tx < 70 ? -9.0f : in.tx > kW - 70 ? 9.0f : 0.0f;
            if (step != 0) scrollTo(scrollAnim_.to + step, now, false);
        }
        if (!in.touchEnded) return Action::Redraw;
        touchActive_ = false;
        if (dragging_) {
            dragging_ = false;
            TilePos to;
            if (pressed_ < 0 || !dropAt(in.tx, in.ty, to)) return Action::Redraw;
            sel_ = pressed_;
            heldLayout_ = layout_;
            heldFrom_ = {tiles_[size_t(sel_)].group, tiles_[size_t(sel_)].index};
            moveSelected(to, now);
            nameNewGroup();
            return Action::LayoutChanged;
        }
        if (editPress_ == 4) {
            const int g = groupNameAt(in.tx, in.ty);
            if (g < 0 || g != groupNameAt(touchX0_, touchY0_)) return Action::Redraw;
            return askGroupName(groups_[size_t(g)].index) ? Action::LayoutChanged : Action::Redraw;
        }
        if (editPress_ && editPress_ == editHit(in.tx, in.ty))
            return editPress_ == 1 ? remove() : editPress_ == 2 ? resize() : Action::AddTiles;
        return Action::Redraw;
    }

    if (held_) {
        if (in.down & BtnB) {  // cancel: everything back as it was
            layout_ = heldLayout_;
            held_ = false;
            relayout();
            selectAt(heldFrom_, now);
            return Action::Redraw;
        }
        if (in.down & (BtnA | BtnPlus | BtnMinus)) {
            held_ = false;
            nameNewGroup();
            return Action::LayoutChanged;
        }
    } else {
        if (in.down & (BtnB | BtnMinus)) {
            closeEdit(now);
            return Action::Redraw;
        }
        if (in.down & BtnL) return Action::AddTiles;
        if (in.down & (BtnZL | BtnZR)) return jumpGroup((in.down & BtnZR) ? 1 : -1, now) ? Action::Redraw : result;
        if (tiles_.empty()) return result;
        const Tile& t = tiles_[size_t(sel_)];
        if (in.down & BtnA) {
            held_ = true;
            heldLayout_ = layout_;
            heldFrom_ = {t.group, t.index};
            return Action::Redraw;
        }
        if (in.down & BtnPlus) return Action::Look;
        if (in.down & BtnX) return resize();
        if (in.down & BtnY) return remove();
        if (in.down & BtnR) return askGroupName(t.group) ? Action::LayoutChanged : Action::Redraw;
    }
    const int dx = (in.down & BtnRight) ? 1 : (in.down & BtnLeft) ? -1 : 0;
    const int dy = dx ? 0 : (in.down & BtnDown) ? 1 : (in.down & BtnUp) ? -1 : 0;
    if ((dx || dy) && !tiles_.empty()) {
        std::vector<Rect> rects;
        rects.reserve(tiles_.size());
        for (const auto& t : tiles_) rects.push_back(t.rect);
        if (held_ && dx) {  // sideways always gets further: no swapping back and forth with a big tile
            const Tile& cur = tiles_[size_t(sel_)];
            for (size_t i = 0; i < tiles_.size(); ++i) {
                const Tile& t = tiles_[i];
                const int step = t.group != cur.group ? t.group - cur.group : t.index - cur.index;
                if (step * dx < 0) rects[i].x -= float(dx) * 1e6f;  // behind it, so never next
            }
        }
        const int next = moveFocus(rects, sel_, dx, dy);
        if (!held_) {
            if (next >= 0) sel_ = next;
            ensureVisible(sel_, now);
        } else if (next >= 0) {
            moveSelected({tiles_[size_t(next)].group, tiles_[size_t(next)].index}, now);
        } else if (dx > 0) {
            moveSelected({int(layout_.groups.size()), 0}, now);  // past the last tile: a new group
        }
        return Action::Redraw;
    }
    return result;
}

void StartScreen::drawEditHeader(NVGcontext* vg) {
    const float cy = 30 + 76 / 2.0f;
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
    nvgFillColor(vg, theme::white());
    nvgFontFace(vg, theme::kLight);
    nvgFontSize(vg, 36);
    nvgText(vg, theme::kMarginLeft, cy - 11, "Edit tiles", nullptr);
    std::string line = "Drag a tile to move it, tap a group name to change it, or use the buttons below.";
    if (!status_.empty()) line = status_;
    else if (held_) line = "Move it with the D-pad. Right of the last tile starts a new group.";
    else if (settings_.tileOrder)
        line = "This is your own layout. Start shows it sorted by: " + tileOrders()[size_t(settings_.tileOrder)] + ".";
    nvgFontFace(vg, theme::kRegular);
    nvgFontSize(vg, 16);
    nvgText(vg, theme::kMarginLeft + 1, cy + 21, ui::fitText(vg, line, 800).c_str(), nullptr);
}

// Drawn inside the strip, over the tiles.
void StartScreen::drawEditOverlay(NVGcontext* vg, uint64_t now) {
    const bool dragTile = touchActive_ && dragging_ && pressed_ >= 0;
    TilePos to;
    const bool canDrop = dragTile && dropAt(dragX_, dragY_, to);
    const bool newGroup = canDrop && to.group == int(layout_.groups.size());

    // "Add tiles" after the last group; while moving, it is where a new group starts.
    const float ax = addRect_.x - scroll_;
    if (ax < kW) {
        nvgBeginPath(vg);
        nvgRect(vg, ax + 1, addRect_.y + 1, addRect_.w - 2, addRect_.h - 2);
        nvgFillColor(vg, nvgRGBAf(1, 1, 1, newGroup ? 0.25f : 0.08f));
        nvgFill(vg);
        nvgStrokeColor(vg, nvgRGBAf(1, 1, 1, 0.7f));
        nvgStrokeWidth(vg, 2);
        nvgStroke(vg);
        const float cx = ax + addRect_.w / 2, cy = addRect_.y + addRect_.h / 2 - 12;
        nvgBeginPath(vg);
        nvgMoveTo(vg, cx - 18, cy), nvgLineTo(vg, cx + 18, cy);
        nvgMoveTo(vg, cx, cy - 18), nvgLineTo(vg, cx, cy + 18);
        nvgStrokeColor(vg, theme::white());
        nvgStrokeWidth(vg, 3);
        nvgStroke(vg);
        nvgFontFace(vg, theme::kRegular);
        nvgFontSize(vg, 15);
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, theme::white());
        nvgText(vg, ax + 12, addRect_.y + addRect_.h - 18, dragTile || held_ ? "New group" : "Add tiles", nullptr);
    }
    if (tiles_.empty()) return;

    if (dragTile) {
        if (canDrop && !newGroup) {  // the tile whose place it takes, or the end of the group
            Rect mark {0, 0, 0, 0};
            for (const auto& t : tiles_)
                if (t.group == to.group && t.index <= to.index) mark = t.rect;
            const bool atEnd = to.index >= int(layout_.groups[size_t(to.group)].tiles.size());
            nvgBeginPath(vg);
            if (atEnd) nvgRect(vg, mark.x + mark.w + 2 - scroll_, mark.y, 4, mark.h);
            else nvgRect(vg, mark.x - scroll_ - 3, mark.y - 3, mark.w + 6, mark.h + 6);
            nvgStrokeColor(vg, theme::highlight());
            nvgStrokeWidth(vg, 4);
            nvgStroke(vg);
        }
        const Tile& t = tiles_[size_t(pressed_)];  // the tile under the finger
        nvgSave(vg);
        nvgTranslate(vg, dragX_ - touchX0_, dragY_ - touchY0_);
        nvgGlobalAlpha(vg, 0.9f);
        drawTile(vg, t, t.rect.x - scroll0_, now);
        nvgRestore(vg);
        return;
    }

    // Corner buttons on the selected tile: remove and resize.
    if (held_) return;
    const Rect& r = tiles_[size_t(sel_)].rect;
    const float rx = r.x + r.w - scroll_;
    for (int i = 0; i < 2; ++i) {
        const float cy = i ? r.y + r.h : r.y;
        nvgBeginPath(vg);
        nvgCircle(vg, rx, cy, kDisc);
        nvgFillColor(vg, theme::white());
        nvgFill(vg);
        nvgStrokeColor(vg, theme::deep());
        nvgStrokeWidth(vg, 2);
        nvgStroke(vg);
        nvgBeginPath(vg);
        if (i == 0) {  // a cross
            nvgMoveTo(vg, rx - 6, cy - 6), nvgLineTo(vg, rx + 6, cy + 6);
            nvgMoveTo(vg, rx + 6, cy - 6), nvgLineTo(vg, rx - 6, cy + 6);
        } else {  // a two-headed diagonal arrow
            nvgMoveTo(vg, rx - 7, cy - 7), nvgLineTo(vg, rx + 7, cy + 7);
            nvgMoveTo(vg, rx - 7, cy - 1), nvgLineTo(vg, rx - 7, cy - 7), nvgLineTo(vg, rx - 1, cy - 7);
            nvgMoveTo(vg, rx + 7, cy + 1), nvgLineTo(vg, rx + 7, cy + 7), nvgLineTo(vg, rx + 1, cy + 7);
        }
        nvgStrokeWidth(vg, 2.5f);
        nvgStroke(vg);
    }
}

void StartScreen::drawEditFooter(NVGcontext* vg) {
    float right = kW - theme::kMarginRight;
    auto hint = [&](const char* glyph, const char* label) { right = ui::drawHint(vg, right, glyph, label) - 28; };
    if (held_) {
        ui::drawHintLeft(vg, theme::kMarginLeft, "B", "Cancel");
        hint("A", "Put down");
        return;
    }
    const float left = ui::drawHintLeft(vg, theme::kMarginLeft, "B", "Done");
    ui::drawHintLeft(vg, left + 28, "L", "Add tiles");
    if (!tiles_.empty()) {
        hint("A", "Move");
        hint("X", "Resize");
        hint("Y", "Remove");
        hint("R", "Group name");
        hint("+", "Picture");
    }
}

}  // namespace ltnx
