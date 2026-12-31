// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Deletes a homebrew: only its .nro, or the folder it is in too. First what, then a page that says exactly what goes and
// asks once more, with Cancel chosen. Looking in the folder and deleting go on next to it.
#pragma once

#include <nanovg.h>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>

#include "core/catalog.hpp"
#include "core/fs.hpp"
#include "core/side_task.hpp"
#include "platform/platform.hpp"

namespace ltnx {

class DeleteScreen {
public:
    enum class Action { None, Redraw, Done };

    explicit DeleteScreen(Platform& p) : p_(p) {}
    ~DeleteScreen() { stop_ = true; }
    DeleteScreen(const DeleteScreen&) = delete;
    DeleteScreen& operator=(const DeleteScreen&) = delete;
    void open(const AppEntry& e);
    bool busy() const { return step_ == Step::Busy; }
    bool looking() const { return step_ == Step::Choose && !looked_; }
    // What the threads found or did. finished: it is over, with what to say about it.
    Action poll(bool& finished, std::string& text, bool& ok);
    Action handle(const Input& in);
    void draw(NVGcontext* vg, uint64_t now) const;

private:
    enum class Step { Choose, Sure, Busy };
    int rows() const { return canFolder() ? 2 : 1; }
    bool canFolder() const { return looked_ && !folder_.empty() && facts_.known && !facts_.own; }
    Action choose(int i);
    void start();
    std::string aboutFolder() const;
    void drawChoose(NVGcontext* vg) const;
    void drawSure(NVGcontext* vg) const;
    void drawBusy(NVGcontext* vg) const;

    Platform& p_;
    AppEntry entry_;
    std::string folder_;  // empty: only the .nro can go
    uint64_t nroBytes_ = 0;
    Step step_ = Step::Choose;
    int focus_ = 0;
    bool withFolder_ = false, looked_ = false, touch_ = false;
    fs::FolderFacts facts_;
    int shown_ = -1;  // files, on the screen now

    std::mutex mutex_;
    fs::FolderFacts found_;  // by the thread
    std::atomic<bool> stop_ {false};  // the look: the page is closed
    std::atomic<int> gone_ {0};
    std::atomic<bool> result_ {false};
    SideTask task_;  // last: it ends first
};

}  // namespace ltnx
