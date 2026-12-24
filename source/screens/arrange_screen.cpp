// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "screens/arrange_screen.hpp"

#include <algorithm>
#include <cmath>
#include <map>

#include "ui/background.hpp"
#include "ui/chrome.hpp"
#include "ui/theme.hpp"

namespace ltnx {
namespace {

constexpr int kCols = 9;
constexpr float kSide = 104, kPitch = (theme::kRight - theme::kMargin - kSide) / (kCols - 1), kRowH = 124;
constexpr float kTop = 104, kBottom = 652, kNameH = 52, kNewH = 90;
constexpr uint64_t kPickMs = 260;

}  // namespace

void ArrangeScreen::open(const StartLayout& layout, const std::vector<AppEntry>& catalog, const AppEntry* selected) {
    held_ = touch_ = removeArmed_ = false;
    focus_ = 0;
    scroll_.set(0);
    layout_ = layout;
    catalog_ = catalog;
    place();
    for (size_t i = 0; i < cells_.size(); ++i) {
        const bool first = cells_[size_t(focus_)].index < 0 && cells_[i].index == 0;
        if (first) focus_ = int(i);
        if (selected && cells_[i].entry >= 0 && entryKey(catalog_[size_t(cells_[i].entry)]) == entryKey(*selected)) {
            focus_ = int(i);
            break;
        }
    }
    if (!cells_.empty()) show(0), scroll_.set(scroll_.to);
}

void ArrangeScreen::setData(const StartLayout& layout, const std::vector<AppEntry>& catalog) {
    if (!held_ && !carrying_) layout_ = layout;  // mid-move this copy is newer
    touch_ = carrying_ = false;
    catalog_ = catalog;
    place();
}

void ArrangeScreen::place() {
    std::map<std::string, int> byKey;
    for (size_t i = 0; i < catalog_.size(); ++i)
        for (const auto& k : keysOf(catalog_[i])) byKey.emplace(k, int(i));
    cells_.clear();
    float y = 0;
    for (size_t g = 0; g < layout_.groups.size(); ++g) {
        std::vector<Cell> row;
        for (size_t i = 0; i < layout_.groups[g].tiles.size(); ++i)
            if (const auto it = byKey.find(layout_.groups[g].tiles[i].key); it != byKey.end()) {
                const auto n = int(row.size());
                row.push_back({int(g), int(i), it->second, {theme::kMargin + float(n % kCols) * kPitch, y + kNameH + ui::rowOf(size_t(n), kCols) * kRowH, kSide, kSide}});
            }
        if (row.empty()) continue;  // nothing of it is installed now
        cells_.push_back({int(g), -1, -1, {theme::kMargin, y, 420, kNameH - 10}});
        cells_.insert(cells_.end(), row.begin(), row.end());
        y += kNameH + (ui::rowOf(size_t(row.size() - 1), kCols) + 1) * kRowH + 14;
    }
    newGroupY_ = y;
    cells_.push_back({int(layout_.groups.size()), -1, -2, {theme::kMargin, y + 6, 210, kNewH - 30}});
    height_ = y + kNewH;
    focus_ = std::clamp(focus_, 0, std::max(0, int(cells_.size()) - 1));
    scroll_.set(std::min(scroll_.to, maxScroll()));
}

const AppEntry* ArrangeScreen::selected() const {
    if (cells_.empty() || cells_[size_t(focus_)].entry < 0) return nullptr;
    return &catalog_[size_t(cells_[size_t(focus_)].entry)];
}

float ArrangeScreen::maxScroll() const { return std::max(0.0f, height_ - (kBottom - kTop)); }

void ArrangeScreen::focusOn(TilePos pos, uint64_t now) {
    for (size_t i = 0; i < cells_.size(); ++i)
        if (cells_[i].group == pos.group && cells_[i].index == pos.index) focus_ = int(i);
    show(now);
}

void ArrangeScreen::show(uint64_t now) {
    if (cells_.empty()) return;
    const ui::Rect& r = cells_[size_t(focus_)].rect;
    float to = scroll_.to;
    if (r.y - kNameH - 8 < to) to = r.y - kNameH - 8;
    if (r.y + r.h + 24 > to + kBottom - kTop) to = r.y + r.h + 24 - (kBottom - kTop);
    if (held_ && cells_[size_t(focus_)].group + 1 == int(layout_.groups.size())) to = std::max(to, std::min(maxScroll(), r.y));  // the way to a new group
    scroll_.animate(scroll_.value(now), std::clamp(to, 0.0f, maxScroll()), now, 220);
}

int ArrangeScreen::cellAt(float x, float y) const {
    if (y < kTop || y > kBottom) return -1;
    for (size_t i = 0; i < cells_.size(); ++i)
        if (cells_[i].rect.has(x, y - kTop + scroll_.to)) return int(i);
    return -1;
}

int ArrangeScreen::wakeMs(uint64_t now) const {
    if (!touch_ || dragging_ || carrying_ || pressed_ < 0) return 1000;
    return now >= touchStart_ + kPickMs ? 0 : int(touchStart_ + kPickMs - now);
}

bool ArrangeScreen::rename(int group) {
    std::string name;
    if (!p_.keyboard("Name of the group", layout_.groups[size_t(group)].name, 24, name) || name == layout_.groups[size_t(group)].name) return false;
    layout_.groups[size_t(group)].name = name;
    return true;
}

// Asks for its name, then for its apps. It is there once it has one.
ArrangeScreen::Action ArrangeScreen::newGroup() {
    std::string name;
    if (!p_.keyboard("Name of the new group", "", 24, name)) return Action::Redraw;
    addTo_ = name.empty() ? "New group" : name;
    return Action::AddApps;
}

ArrangeScreen::Action ArrangeScreen::remove(uint64_t now) {
    const Cell c = cells_[size_t(focus_)];
    auto& groups = layout_.groups;
    auto& tiles = groups[size_t(c.group)].tiles;
    tiles.erase(tiles.begin() + c.index);
    if (tiles.empty()) groups.erase(groups.begin() + c.group);
    place();
    if (cells_[size_t(focus_)].index < 0 && focus_ > 0) --focus_;
    show(now);
    return Action::Changed;
}

// Puts it down for good. A group it started gets a name.
ArrangeScreen::Action ArrangeScreen::putDown() {
    held_ = carrying_ = false;
    order_ = 0;  // sorted by hand: that is what Home should show
    if (!cells_.empty())
        if (const int g = cells_[size_t(focus_)].group; layout_.groups[size_t(g)].name.empty()) rename(g);
    return Action::Changed;
}

// Row by row through its own group, then into the next one; past the last one: a new group.
ArrangeScreen::Action ArrangeScreen::move(int dx, int dy, uint64_t now) {
    const Cell c = cells_[size_t(focus_)];
    const int size = int(layout_.groups[size_t(c.group)].tiles.size()), last = int(layout_.groups.size()) - 1;
    TilePos to {c.group, c.index + dx + dy * kCols};
    if (dy > 0 && to.index >= size) {
        if (c.index / kCols < (size - 1) / kCols) to.index = size - 1;
        else to = {c.group + 1, c.index % kCols};
    } else if (dy < 0 && to.index < 0) {
        if (c.group == 0) return Action::Redraw;
        const int n = int(layout_.groups[size_t(c.group - 1)].tiles.size());
        to = {c.group - 1, std::min(n, n / kCols * kCols + c.index)};
    } else if (dx < 0 && to.index < 0) {
        if (c.group == 0) return Action::Redraw;
        to = {c.group - 1, int(layout_.groups[size_t(c.group - 1)].tiles.size())};
    } else if (dx > 0 && to.index >= size) {
        to = {c.group + 1, 0};
    }
    if (to.group > last + 1) return Action::Redraw;
    const TilePos at = moveTile(layout_, {c.group, c.index}, to);
    place();
    focusOn(at, now);
    return Action::Redraw;
}

// The nearest cell in that direction.
void ArrangeScreen::walk(int dx, int dy, uint64_t now) {
    if (cells_.empty()) return;
    if (dx) {
        const int next = focus_ + dx;
        if (next >= 0 && next < int(cells_.size())) focus_ = next;
    } else {
        const ui::Rect& a = cells_[size_t(focus_)].rect;
        int best = -1;
        float score = 1e9f;
        for (size_t i = 0; i < cells_.size(); ++i) {
            const ui::Rect& b = cells_[i].rect;
            const float along = (b.y - a.y) * float(dy);
            if (along < 1) continue;
            const float s = along * 4 + std::fabs(b.x - a.x);
            if (s < score) score = s, best = int(i);
        }
        if (best >= 0) focus_ = best;
    }
    show(now);
}

ArrangeScreen::Action ArrangeScreen::handle(const Input& in, uint64_t now) {
    if (in.down & BtnPlus) {
        if (held_) putDown();
        return Action::Exit;
    }
    Action result = in.redraw ? Action::Redraw : Action::None;
    const bool armed = removeArmed_;
    if (in.down || in.touchBegan) removeArmed_ = false;
    if (armed && !removeArmed_) result = Action::Redraw;

    if (in.touchBegan) {
        if (held_) putDown();
        touch_ = true;
        dragging_ = carrying_ = false;
        touchStart_ = now;
        touchX0_ = x_ = in.tx, touchY0_ = y_ = in.ty;
        scroll0_ = scroll_.value(now);
        scroll_.set(scroll0_);
        pressed_ = cellAt(in.tx, in.ty);
        // The cross of the app that has the focus sticks out of it a little.
        if (!cells_.empty() && cells_[size_t(focus_)].entry >= 0) {
            const ui::Rect& r = cells_[size_t(focus_)].rect;
            const float cx = r.x + r.w - 6, cy = r.y + 6 - scroll_.to + kTop;
            if (std::hypot(in.tx - cx, in.ty - cy) < 28) {
                touch_ = false;
                return remove(now);
            }
        }
    }
    if (touch_) {
        x_ = in.tx, y_ = in.ty;
        const bool app = pressed_ >= 0 && cells_[size_t(pressed_)].entry >= 0;
        if (!dragging_ && !carrying_) {
            if (std::fabs(x_ - touchX0_) > 12 || std::fabs(y_ - touchY0_) > 12) dragging_ = true;
            else if (app && now >= touchStart_ + kPickMs) carrying_ = true, focus_ = pressed_, before_ = layout_;
        }
        if (carrying_) {
            if (y_ < kTop + 40) scroll_.set(std::max(0.0f, scroll_.to - 9));
            if (y_ > kBottom - 40) scroll_.set(std::min(maxScroll(), scroll_.to + 9));
            const Cell c = cells_[size_t(focus_)];
            const float inside = y_ - kTop + scroll_.to;
            if (const int over = cellAt(x_, y_); over >= 0 && over != focus_ && cells_[size_t(over)].entry >= 0) {
                const TilePos at = moveTile(layout_, {c.group, c.index}, {cells_[size_t(over)].group, cells_[size_t(over)].index});
                place();
                for (size_t i = 0; i < cells_.size(); ++i)
                    if (cells_[i].group == at.group && cells_[i].index == at.index) focus_ = int(i);
            } else if (inside > newGroupY_ && in.touchEnded) {
                const TilePos at = moveTile(layout_, {c.group, c.index}, {int(layout_.groups.size()), 0});
                place();
                focusOn(at, now);
            }
        } else if (dragging_) {
            scroll_.set(std::clamp(scroll0_ - (y_ - touchY0_), 0.0f, maxScroll()));
        }
        if (!in.touchEnded) return dragging_ || carrying_ ? Action::Redraw : result;
        touch_ = false;
        if (carrying_) return putDown();
        if (dragging_ || pressed_ < 0) return Action::Redraw;
        focus_ = pressed_;
        if (cells_[size_t(pressed_)].entry == -2) return newGroup();
        if (!app) return rename(cells_[size_t(pressed_)].group) ? Action::Changed : Action::Redraw;
        return Action::Redraw;
    }

    const int dx = (in.down & BtnRight) ? 1 : (in.down & BtnLeft) ? -1 : 0;
    const int dy = dx ? 0 : (in.down & BtnDown) ? 1 : (in.down & BtnUp) ? -1 : 0;
    if (held_) {
        if (in.down & BtnB) {  // back to where it was
            held_ = false;
            layout_ = before_;
            place();
            return Action::Redraw;
        }
        if (in.down & BtnA) return putDown();
        return dx || dy ? move(dx, dy, now) : result;
    }
    if (in.down & (BtnB | BtnMinus)) return Action::Back;
    if (in.down & BtnZR) {
        order_ = (order_ + 1) % int(tileOrders().size());
        return Action::Redraw;
    }
    if (in.down & BtnY) {  // into the group with the focus
        const int g = cells_[size_t(focus_)].group;
        addTo_ = g < int(layout_.groups.size()) ? layout_.groups[size_t(g)].name : "";
        return Action::AddApps;
    }
    if (dx || dy) {
        walk(dx, dy, now);
        return Action::Redraw;
    }
    const Cell c = cells_[size_t(focus_)];
    if (c.entry >= 0) {
        if (in.down & BtnA) {
            held_ = true;
            before_ = layout_;
            show(now);
            return Action::Redraw;
        }
        if (in.down & BtnX) return remove(now);
    } else if (c.entry == -2) {
        if (in.down & BtnA) return newGroup();
    } else {
        if (in.down & BtnX) {
            if (!armed) {
                removeArmed_ = true;
                return Action::Redraw;
            }
            removeGroup(layout_, c.group);
            place();
            show(now);
            return Action::Changed;
        }
        if (in.down & BtnA) return rename(c.group) ? Action::Changed : Action::Redraw;
        if (in.down & (BtnL | BtnR)) {
            const int to = c.group + ((in.down & BtnR) ? 1 : -1);
            if (to < 0 || to >= int(layout_.groups.size())) return Action::Redraw;
            moveGroup(layout_, c.group, to);
            place();
            focusOn({to, -1}, now);
            return Action::Changed;
        }
    }
    return result;
}

void ArrangeScreen::draw(NVGcontext* vg, uint64_t now) {
    ui::drawBackdrop(vg, ui::Behind::Page, now);
    const float titleRight = ui::drawTitle(vg, "Edit home screen", theme::kMargin);
    const AppEntry* chosen = selected();
    std::string note = held_ && chosen ? "Moving " + chosen->name : chosen ? chosen->name : "";
    ui::text(vg, titleRight + 20, ui::kTitleCy + 3, note, 19, theme::kMedium, theme::muted(), NVG_ALIGN_LEFT, theme::kRight - titleRight - 20);

    const float scroll = scroll_.value(now);
    nvgSave(vg);
    nvgScissor(vg, 0, kTop - 14, 1280, kBottom - kTop + 14);
    nvgTranslate(vg, 0, kTop - scroll);
    const Cell* focused = cells_.empty() ? nullptr : &cells_[size_t(focus_)];
    for (const Cell& c : cells_) {
        const ui::Rect& r = c.rect;
        if (r.y + r.h < scroll - 20 || r.y > scroll + kBottom - kTop) continue;
        const bool here = &c == focused;
        if (c.entry == -2) {
            if (held_ || carrying_) continue;  // the place to put an app down is there
            ui::fillRound(vg, r.x, r.y, r.w, r.h, r.h / 2, theme::card());
            ui::drawSymbol(vg, ui::Symbol::Plus, r.x + 34, r.y + r.h / 2, 24, theme::white(), 2.2f);
            ui::text(vg, r.x + 60, r.y + r.h / 2, "New group", 20, theme::kSemiBold, theme::white());
            if (here) ui::focusRing(vg, r.x, r.y, r.w, r.h, r.h / 2);
            continue;
        }
        if (c.entry < 0) {
            const std::string& name = layout_.groups[size_t(c.group)].name;
            const float w = ui::text(vg, r.x, r.y + r.h / 2, name.empty() ? "No name" : name, 24, theme::kBold, theme::white());
            if (here) {
                ui::drawSymbol(vg, ui::Symbol::Pencil, r.x + w + 24, r.y + r.h / 2, 22, theme::white());
                ui::focusRing(vg, r.x - 12, r.y, w + 56, r.h, 12);
            }
            continue;
        }
        const bool lifted = here && carrying_;
        nvgGlobalAlpha(vg, lifted ? 0.25f : held_ && !here ? 0.6f : 1);
        ui::drawIcon(vg, icons_, p_, catalog_[size_t(c.entry)], r.x, r.y, r.w, 18);
        nvgGlobalAlpha(vg, 1);
        if (!here || lifted) continue;
        if (held_) {  // arrows: it moves
            ui::fillRound(vg, r.x + r.w / 2 - 20, r.y + r.h / 2 - 20, 40, 40, 20, theme::white());
            ui::drawSymbol(vg, ui::Symbol::Check, r.x + r.w / 2, r.y + r.h / 2, 24, theme::ink(), 2.4f);
        }
        ui::focusRing(vg, r.x, r.y, r.w, r.h, 18);
        if (!held_) {
            ui::fillRound(vg, r.x + r.w - 21, r.y - 9, 30, 30, 15, theme::danger());
            ui::drawSymbol(vg, ui::Symbol::Cross, r.x + r.w - 6, r.y + 6, 18, theme::white(), 2.4f);
        }
    }
    if ((held_ || carrying_) && !cells_.empty()) {
        nvgBeginPath(vg);
        nvgRoundedRect(vg, theme::kMargin, newGroupY_ + 6, theme::kRight - theme::kMargin, kNewH - 26, 16);
        nvgStrokeColor(vg, theme::white(0.45f));
        nvgStrokeWidth(vg, 2);
        nvgStroke(vg);
        ui::text(vg, 640, newGroupY_ + 6 + (kNewH - 26) / 2, "Down here: a new group", 18, theme::kMedium, theme::muted(), NVG_ALIGN_CENTER);
    }
    if (cells_.size() == 1) ui::text(vg, theme::kMargin, 110, "Nothing on the home screen. Press Y to add apps.", 20, theme::kMedium, theme::white());
    nvgRestore(vg);
    if (carrying_ && chosen) ui::drawIcon(vg, icons_, p_, *chosen, x_ - 60, y_ - 60, 120, 20);

    float left = theme::kMargin, right = theme::kRight;
    if (held_) {
        ui::drawHintLeft(vg, left, "B", "Cancel");
        ui::drawHint(vg, right, "A", "Put down");
        return;
    }
    left = ui::drawHintLeft(vg, left, "B", "Done");
    left = ui::drawHintLeft(vg, left, "Y", "Add apps");
    ui::drawHintLeft(vg, left, "ZR", ("Order: " + tileOrders()[size_t(order_)]).c_str());
    if (!focused) return;
    if (focused->entry >= 0) {
        right = ui::drawHint(vg, right, "A", "Move");
        ui::drawHint(vg, right, "X", "Remove");
    } else if (focused->entry == -2) {
        ui::drawHint(vg, right, "A", "New group");
    } else {
        right = ui::drawHint(vg, right, "A", "Rename");
        right = ui::drawHint(vg, right, "X", removeArmed_ ? "Press again to remove the group" : "Remove group");
        right = ui::drawHint(vg, right, "R", "Down");
        ui::drawHint(vg, right, "L", "Up");
    }
}

}  // namespace ltnx
