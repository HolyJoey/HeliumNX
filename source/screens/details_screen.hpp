// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// An app's page: start it, how Start starts it (kept, or for this once), its forwarders, its name and artwork.
#pragma once

#include <map>
#include <string>
#include <utility>
#include <vector>

#include "core/catalog.hpp"
#include "core/config.hpp"
#include "gfx/icon_cache.hpp"
#include "platform/platform.hpp"
#include "ui/widgets.hpp"

namespace ltnx {

class DetailsScreen {
public:
    enum class Action { None, Redraw, Launch, LaunchOnce, TogglePin, OptionsChanged, DeleteForwarder, Look, Rename, ToggleHidden, Back };

    DetailsScreen(Platform& p, IconCache& icons) : p_(p), icons_(icons) {}

    void open(const AppEntry& e, const LaunchOptions& saved, bool pinned);
    void setEntry(const AppEntry& e) { entry_ = e; }  // the same app, with another name or other forwarders
    void setOptions(const LaunchOptions& o) { opts_ = o; }
    void setSizes(std::map<uint64_t, uint64_t> sizes) { sizes_ = std::move(sizes); }  // of its forwarders, by ID
    const std::string& newName() const { return newName_; }  // for Rename; empty = its own name again
    void setPinned(bool pinned) { pinned_ = pinned; }
    void setHidden(bool hidden) { hidden_ = hidden; }
    void setStatus(std::string text, bool error);
    void setPlayText(std::string text) { playText_ = std::move(text); }
    void setGreeny(const GreenyCounts& counts) { greeny_ = counts; }
    // The settings of the app HeliumNX runs in (what "Normal" means), and why
    // launches with others cannot work here (empty if they can).
    void setLaunchInfo(int hostCores, int hostAddressSpace, std::string blocker) {
        hostCores_ = hostCores;
        hostAs_ = hostAddressSpace;
        blocker_ = std::move(blocker);
    }

    Action handle(const Input& in, uint64_t now);
    void draw(NVGcontext* vg, uint64_t now);
    static ui::Rect modesArea();  // "How it starts"

    const AppEntry& entry() const { return entry_; }
    // For a forwarder that does not say what it opens: the homebrew to pick from (path, name).
    void setHomebrew(std::vector<std::pair<std::string, std::string>> list) { homebrew_ = std::move(list); }
    const LaunchOptions& options() const { return opts_; }      // the saved ones: Launch, OptionsChanged
    const LaunchOptions& onceOptions() const { return once_; }  // LaunchOnce
    uint64_t forwarder() const { return forwarder_; }           // DeleteForwarder

private:
    enum class Item { Launch, Pin, Mode, Opens, Forwarder, Name, Look, Hidden, Cores, AddressSpace, Args, Always, OnlyOnce, Keep, Delete };
    struct Cell {
        Item item;
        int value = 0;  // Mode: the StartMode; Forwarder: which one; Cores, AddressSpace: the value
        bool operator==(const Cell&) const = default;
    };
    struct Hit {
        Cell cell;
        float x, y, w, h;
    };
    enum class Panel { None, Homebrew, Custom, Delete };  // over the page

    using Rows = std::vector<std::vector<Cell>>;
    std::vector<Cell> modes() const;
    Rows rows() const;  // focus grid, of the page or the panel over it
    Cell focused() const;
    Action activate(Cell cell);
    Action choose(StartMode mode, bool once);
    void openPanel(Panel panel, int row, int col);
    void closePanel();
    bool isHomebrew() const { return entry_.kind == AppEntry::Kind::Homebrew; }
    bool isGame() const { return !isHomebrew() && !entry_.forwarder; }  // a real one
    std::string opens() const { return opts_.nro.empty() ? entry_.nroPath : opts_.nro; }  // the homebrew behind a forwarder
    std::string blocker(int cores, int addressSpace) const;  // why these cannot be used here
    bool refused(const LaunchOptions& o);                    // says why
    std::string about(StartMode mode) const;
    Action handlePicker(const Input& in);
    void drawPicker(NVGcontext* vg);
    void drawCustom(NVGcontext* vg);
    void drawDelete(NVGcontext* vg);
    void drawModes(NVGcontext* vg, float y);
    float drawForwarders(NVGcontext* vg, float y, int shown);  // both: where the next one goes
    void place(NVGcontext* vg, Cell cell, float x, float y, float w, float h, float r);  // for touch, with the focus
    void drawButton(NVGcontext* vg, Cell cell, const std::string& label, float x, float y, float w, bool on, bool danger = false);

    Platform& p_;
    IconCache& icons_;
    AppEntry entry_;
    LaunchOptions opts_, once_, draft_;  // draft_: in the Custom panel
    std::map<uint64_t, uint64_t> sizes_;
    uint64_t forwarder_ = 0;
    bool pinned_ = false, hidden_ = false;
    Panel panel_ = Panel::None;
    int row_ = 0, col_ = 0, pageRow_ = 0, pageCol_ = 0;
    std::vector<Hit> hits_;  // where items were last drawn, for touch
    bool touchActive_ = false;
    int pressedHit_ = -1;
    std::string status_, playText_, newName_;
    GreenyCounts greeny_;
    bool statusError_ = false;
    int hostCores_ = 3, hostAs_ = 39;
    std::string blocker_;
    std::vector<std::pair<std::string, std::string>> homebrew_;
    static constexpr int kPickRows = 8;
    static constexpr float kPickH = 64;
    int pick_ = 0, pickTop_ = 0, dragTop_ = 0;  // 0: none
    float dragY_ = 0;
};

}  // namespace ltnx
