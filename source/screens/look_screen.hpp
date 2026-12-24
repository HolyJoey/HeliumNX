// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Artwork and icon of an app: background, cover, logo and icon. Found by itself, or picked here from
// SteamGridDB or from the user's own pictures in /config/HolyLauncher/pictures.
#pragma once

#include <map>
#include <set>
#include <string>
#include <vector>

#include "core/catalog.hpp"
#include "core/looks.hpp"
#include "core/steamgrid.hpp"
#include "gfx/icon_cache.hpp"
#include "platform/platform.hpp"
#include "ui/widgets.hpp"

namespace ltnx {

class LookScreen {
public:
    enum class Action { None, Redraw, Changed, Refresh /* find the artwork again */, Phone /* a picture from there */, Back, Exit };

    LookScreen(Platform& p, IconCache& icons);

    void open(const AppEntry& e, const AppLook& look);
    // A picture that came from a phone, in our own pictures folder: it is the picture of this part now.
    void take(const std::string& name) { value() = name; }
    void reopen() { openPart(part_); }  // after close(), with the same part
    const char* partName() const;       // "cover"
    bool wantsClear() const { return part_ == Part::Logo || part_ == Part::Icon; }
    // Frees the pictures and stops the search. Call when leaving the page.
    void close(NVGcontext* vg);
    const AppEntry& entry() const { return entry_; }
    const AppLook& look() const { return look_; }

    Action handle(const Input& in);
    // Takes in what arrived from the network. Changed: a download finished and is the picture now.
    Action poll(NVGcontext* vg);
    bool busy() { return grid_.busy() || !waiting_.empty(); }
    void draw(NVGcontext* vg, uint64_t now);

private:
    enum class Part { Background, Cover, Logo, Icon };
    struct Shape {
        int cols, rows;
        float w, h, pitchX, pitchY;
    };
    Shape shape() const;
    std::string& value();  // the file picked for this part; empty = automatic
    const std::string& value() const { return const_cast<LookScreen*>(this)->value(); }
    void openPart(Part part);
    int count() const { return 1 + int(own_.size() + found_.size()); }
    bool isCurrent(int cell) const;
    Action pick(int cell);
    void moveTo(int cell);
    void search(const std::string& name);
    std::string statusLine();
    void wantThumbs(NVGcontext* vg);
    void drawCell(NVGcontext* vg, int cell, const ui::Rect& r);
    void drawPreview(NVGcontext* vg);

    Platform& p_;
    IconCache& icons_;
    SteamGrid grid_;
    AppEntry entry_;
    AppLook look_;
    Part part_ = Part::Background;
    std::string term_;                // what was searched for
    std::vector<std::string> own_;    // files in /config/HolyLauncher/pictures
    std::vector<GridPicture> found_;
    std::map<int64_t, int> thumbs_;   // NanoVG images by picture id; 0 = unreadable
    std::vector<SteamGrid::Thumb> waiting_;  // arrived, not on the GPU yet
    std::set<int64_t> drawn_;  // in the last frame
    SteamGrid::State shownState_ = SteamGrid::State::Idle;
    std::string error_;
    bool downloading_ = false;
    int focus_ = 0, top_ = 0;  // cell; first row shown
    ui::Rect tabs_[4];
    bool touchActive_ = false, dragged_ = false;
    float touchX0_ = 0, touchY0_ = 0;
    int top0_ = 0;
};

}  // namespace ltnx
