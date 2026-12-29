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
#include "platform/console.hpp"
#include "platform/platform.hpp"
#include "ui/widgets.hpp"

namespace ltnx {

class PlayScreen {
public:
    enum class Action { None, Redraw, Start, Details, SwitchUser, Reset, Back, Exit };

    PlayScreen(Platform& p, IconCache& icons) : p_(p), icons_(icons) {}
    struct Entry {
        AppEntry app;
        PlayItem item;
    };
    // keep: back from the page of one of them, with the same suggestion
    // loading: the times of this user are still being looked up
    void open(std::vector<Entry> all, bool keep, bool loading);
    // Starts with the current one. With one user there is nothing to choose: all of it is theirs.
    void setPeople(std::vector<ConsoleUser> users, const std::string& current);
    std::string user() const;  // whose times to show; empty: everyone
    const AppEntry* selected() const;  // the suggestion, or the one in the list
    Action handle(const Input& in);
    void draw(NVGcontext* vg, uint64_t now);

private:
    void another();
    int listed() const { return int(list_.size()); }
    void drawPick(NVGcontext* vg);
    void drawList(NVGcontext* vg);
    void drawUser(NVGcontext* vg);
    void drawPeople(NVGcontext* vg);
    bool canReset() const;  // the system keeps the times of games itself
    ui::Rect answer(int i) const;  // 0: keep it, 1: reset
    Action answered(int i);
    Action handleReset(const Input& in);
    void drawReset(NVGcontext* vg);
    bool choice() const { return people_.size() > 1; }
    ui::Rect row(int i) const;
    Action pickUser(int i);
    Action handlePeople(const Input& in);
    std::string userName() const;

    Platform& p_;
    IconCache& icons_;
    std::vector<AppEntry> apps_;
    std::vector<PlayItem> items_;  // the same order
    std::vector<int> list_;        // those that were played, most first
    std::set<std::string> shown_;
    uint64_t minutes_ = 0;
    int pick_ = -1;
    std::vector<ConsoleUser> people_;  // when there is a choice, the last one is everyone
    int person_ = 0, row_ = 0;
    bool onUser_ = false, choosing_ = false, loading_ = false, resetting_ = false;
    ui::Rect chip_;
    bool onList_ = false;
    int sel_ = 0, top_ = 0;
    bool touch_ = false, dragged_ = false;
    float touchX0_ = 0, touchY0_ = 0;
    int top0_ = 0;
};

}  // namespace ltnx
