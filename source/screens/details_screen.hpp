// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// An app's options page: start, keep on the home screen, launch options and facts. In "once" mode the options apply to one launch and are
// not saved ("Launch once with…").
#pragma once

#include <string>
#include <utility>
#include <vector>

#include "core/catalog.hpp"
#include "core/config.hpp"
#include "gfx/icon_cache.hpp"
#include "platform/platform.hpp"

namespace ltnx {

class DetailsScreen {
public:
    enum class Action { None, Redraw, Launch, TogglePin, OptionsChanged, Look, Rename, ToggleHidden, Back, Exit };

    DetailsScreen(Platform& p, IconCache& icons) : p_(p), icons_(icons) {}

    // once: start in "Launch once" mode.
    void open(const AppEntry& e, const LaunchOptions& saved, bool pinned, bool once);
    void setEntry(const AppEntry& e) { entry_ = e; }  // the same app, with another name
    const std::string& newName() const { return newName_; }  // for Rename; empty = its own name again
    void setPinned(bool pinned) { pinned_ = pinned; }
    void setHidden(bool hidden) { hidden_ = hidden; }
    void setStatus(std::string text, bool error);
    void setPlayText(std::string text) { playText_ = std::move(text); }
    // For the CPU cores and address space rows: the settings of the app
    // HeliumNX runs in (what "Default" means), and why those launches cannot
    // work here (empty if they can).
    void setLaunchInfo(int hostCores, int hostAddressSpace, std::string blocker) {
        hostCores_ = hostCores;
        hostAs_ = hostAddressSpace;
        blocker_ = std::move(blocker);
    }

    Action handle(const Input& in, uint64_t now);
    void draw(NVGcontext* vg, uint64_t now);

    const AppEntry& entry() const { return entry_; }
    // For a forwarder that does not say what it opens: the homebrew to pick from (path, name).
    void setHomebrew(std::vector<std::pair<std::string, std::string>> list) { homebrew_ = std::move(list); }
    const LaunchOptions& options() const { return opts_; }  // what Launch should use
    bool once() const { return once_; }

private:
    enum class Item { Launch, Pin, Once, Args, Forwarder, Opens, Cores, AddressSpace, Name, Look, Hidden };
    struct Hit {
        Item item;
        float x, y, w, h;
    };

    std::vector<std::vector<Item>> rows() const;  // focus grid: buttons, then one row per option
    Action activate(Item item);
    bool isHomebrew() const { return entry_.kind == AppEntry::Kind::Homebrew; }
    bool isGame() const { return !isHomebrew() && !entry_.forwarder; }  // a real one
    std::string opens() const { return opts_.nro.empty() ? entry_.nroPath : opts_.nro; }  // the homebrew behind a forwarder
    std::string blocker(int cores, int addressSpace) const;  // why these cannot be used here
    Action changed() const { return once_ ? Action::Redraw : Action::OptionsChanged; }
    Action handlePicker(const Input& in);
    void drawPicker(NVGcontext* vg);

    Platform& p_;
    IconCache& icons_;
    AppEntry entry_;
    LaunchOptions opts_;
    bool pinned_ = false, hidden_ = false;
    bool once_ = false;
    int row_ = 0, col_ = 0;
    std::vector<Hit> hits_;  // where items were last drawn, for touch
    bool touchActive_ = false;
    int pressedHit_ = -1;
    std::string status_, playText_, newName_;
    bool statusError_ = false;
    int hostCores_ = 3, hostAs_ = 39;
    std::string blocker_;
    std::vector<std::pair<std::string, std::string>> homebrew_;
    bool picking_ = false;
    static constexpr int kPickRows = 8;
    static constexpr float kPickH = 64;
    int pick_ = 0, pickTop_ = 0, dragTop_ = 0;  // 0: none
    float dragY_ = 0;
    Action cycle(Item item, int dir);
};

}  // namespace ltnx
