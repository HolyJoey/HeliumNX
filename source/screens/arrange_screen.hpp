// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Edit the home screen: every group with its apps. Pick apps up and put them down, take them off,
// name and move groups. Buttons or fingers.
#pragma once

#include <string>
#include <vector>

#include "core/catalog.hpp"
#include "core/config.hpp"
#include "gfx/icon_cache.hpp"
#include "platform/platform.hpp"
#include "ui/anim.hpp"
#include "ui/widgets.hpp"

namespace ltnx {

class ArrangeScreen {
public:
    enum class Action { None, Redraw, Changed /* save layout() */, AddApps, Back, Exit };

    ArrangeScreen(Platform& p, IconCache& icons) : p_(p), icons_(icons) {}

    void open(const StartLayout& layout, const std::vector<AppEntry>& catalog, const AppEntry* selected);
    void setData(const StartLayout& layout, const std::vector<AppEntry>& catalog);
    void setOrder(int tileOrder) { order_ = tileOrder; }  // how Home sorts each group: AppSettings::tileOrder
    int order() const { return order_; }                  // ZR changes it; putting an app down makes it "My own order"
    const StartLayout& layout() const { return layout_; }
    const AppEntry* selected() const;
    const std::string& addTo() const { return addTo_; }  // AddApps: the name of the group for them. Empty: by kind

    Action handle(const Input& in, uint64_t now);
    bool animating(uint64_t now) const { return scroll_.running(now) || (touch_ && (dragging_ || carrying_)); }
    int wakeMs(uint64_t now) const;
    void draw(NVGcontext* vg, uint64_t now);

private:
    struct Cell {
        int group, index;  // into layout_; index -1: the group's name
        int entry;         // into catalog_, -1 for a name, -2 for "New group"
        ui::Rect rect;     // without scrolling
    };
    void place();
    void focusOn(TilePos pos, uint64_t now);
    void show(uint64_t now);
    int cellAt(float x, float y) const;
    float maxScroll() const;
    Action move(int dx, int dy, uint64_t now);  // the app that is picked up
    void walk(int dx, int dy, uint64_t now);    // the focus
    Action putDown();
    bool rename(int group);
    Action newGroup();
    Action remove(uint64_t now);

    Platform& p_;
    IconCache& icons_;
    StartLayout layout_, before_;
    std::vector<AppEntry> catalog_;
    std::vector<Cell> cells_;
    float height_ = 0, newGroupY_ = 0;
    int focus_ = 0;
    int order_ = 0;
    bool held_ = false;  // picked up with A
    bool removeArmed_ = false;  // X on a group: once more
    std::string addTo_;
    ui::Tween scroll_;

    bool touch_ = false, dragging_ = false, carrying_ = false;
    int pressed_ = -1;
    float touchX0_ = 0, touchY0_ = 0, x_ = 0, y_ = 0, scroll0_ = 0;
    uint64_t touchStart_ = 0;
};

}  // namespace ltnx
