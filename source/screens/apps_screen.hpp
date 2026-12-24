// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// All apps: every game and homebrew as covers, by name. Tabs for the kinds, a search, and the page
// to put apps on the home screen.
#pragma once

#include <string>
#include <vector>

#include "core/catalog.hpp"
#include "core/config.hpp"
#include "core/looks.hpp"
#include "gfx/icon_cache.hpp"
#include "platform/platform.hpp"
#include "ui/anim.hpp"
#include "ui/widgets.hpp"

namespace ltnx {

class AppsScreen {
public:
    enum class Action { None, Redraw, Launch, Details, TogglePin, Back, Exit };

    // `layout` is read for what is on the home screen, `looks` for hidden and new apps. Both must outlive the screen.
    AppsScreen(Platform& p, IconCache& icons, const StartLayout& layout, const LookStore& looks)
        : p_(p), icons_(icons), layout_(layout), looks_(looks) {}

    void setShowHidden(bool show);
    void setEntries(const std::vector<AppEntry>& entries);  // keeps the selection where possible
    void setStatus(std::string text, bool error) { status_ = std::move(text), statusError_ = error; }
    void select(const AppEntry& e);  // if it is in the list
    // From Edit: A and a tap put an app on the home screen or take it off.
    void setAddMode(bool on) { addMode_ = on; }
    void setAddTo(std::string group) { addTo_ = std::move(group); }  // add mode: into the group of this name. Empty: by kind
    bool added(const AppEntry& e) const { return addTo_.empty() ? isPinned(layout_, e) : inGroup(layout_, findGroup(layout_, addTo_), e); }
    void startSearch();  // opens the keyboard

    Action handle(const Input& in, uint64_t now);
    bool animating(uint64_t now) const { return scroll_.running(now) || (touch_ && dragging_); }
    int wakeMs(uint64_t now) const;
    void draw(NVGcontext* vg, uint64_t now);
    const AppEntry* selected() const;

private:
    enum class Kind { All, Games, Homebrew };
    void rebuild();
    void moveTo(int index, uint64_t now);
    void jumpLetter(int dir, uint64_t now);
    float maxScroll() const;
    int at(float x, float y) const;  // into shown_, -1: none

    Platform& p_;
    IconCache& icons_;
    const StartLayout& layout_;
    const LookStore& looks_;
    std::vector<AppEntry> entries_;
    std::vector<int> shown_;  // into entries_
    int sel_ = 0;             // into shown_
    Kind kind_ = Kind::All;
    std::string addTo_;
    bool showHidden_ = false, addMode_ = false;
    std::string filter_, status_;
    bool statusError_ = false;
    ui::Tween scroll_;
    ui::Rect tabs_[3], search_;
    bool touch_ = false, dragging_ = false, held_ = false;
    int pressed_ = -1;
    float touchX0_ = 0, touchY0_ = 0, scroll0_ = 0;
    uint64_t touchStart_ = 0;
};

}  // namespace ltnx
