// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Play time: what was played most, and "Pick for me", which suggests one game. Nothing starts before Start.
#pragma once

#include <nanovg.h>

#include <set>
#include <string>
#include <vector>

#include "core/catalog.hpp"
#include "core/play.hpp"
#include "gfx/icon_cache.hpp"
#include "platform/platform.hpp"

namespace ltnx {

class PlayScreen {
public:
    enum class Action { None, Redraw, Start, Details, Back, Exit };

    PlayScreen(Platform& p, IconCache& icons) : p_(p), icons_(icons) {}
    struct Entry {
        AppEntry app;
        PlayItem item;
    };
    // keep: back from the page of one of them, with the same suggestion
    void open(std::vector<Entry> all, bool keep);
    const AppEntry* selected() const;  // the suggestion, or the one in the list
    Action handle(const Input& in);
    void draw(NVGcontext* vg, uint64_t now);

private:
    void another();
    int listed() const { return int(list_.size()); }
    void drawPick(NVGcontext* vg);
    void drawList(NVGcontext* vg);

    Platform& p_;
    IconCache& icons_;
    std::vector<AppEntry> apps_;
    std::vector<PlayItem> items_;  // the same order
    std::vector<int> list_;        // those that were played, most first
    std::set<std::string> shown_;
    uint64_t minutes_ = 0;
    int pick_ = -1;
    bool onList_ = false;
    int sel_ = 0, top_ = 0;
    bool touch_ = false, dragged_ = false;
    float touchX0_ = 0, touchY0_ = 0;
    int top0_ = 0;
};

}  // namespace ltnx
