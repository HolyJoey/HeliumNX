// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// An app's options page: start, keep on the home screen, launch options and facts. In "once" mode the options apply to one launch and are
// not saved ("Launch once with…").
#pragma once

#include <string>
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
    // HolyLauncher runs in (what "Default" means), and why those launches cannot
    // work here (empty if they can).
    void setLaunchInfo(int hostCores, int hostAddressSpace, std::string blocker) {
        hostCores_ = hostCores;
        hostAs_ = hostAddressSpace;
        blocker_ = std::move(blocker);
    }

    Action handle(const Input& in, uint64_t now);
    void draw(NVGcontext* vg, uint64_t now);

    const AppEntry& entry() const { return entry_; }
    const LaunchOptions& options() const { return opts_; }  // what Launch should use
    bool once() const { return once_; }

private:
    enum class Item { Launch, Pin, Once, Args, Forwarder, Cores, AddressSpace, Name, Look, Hidden };
    struct Hit {
        Item item;
        float x, y, w, h;
    };

    std::vector<std::vector<Item>> rows() const;  // focus grid: buttons, then one row per option
    Action activate(Item item);
    bool isHomebrew() const { return entry_.kind == AppEntry::Kind::Homebrew; }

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
    Action cycle(Item item, int dir);
};

}  // namespace ltnx
