// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// The catalog of apps and games, kept fresh in the background.
//
// start() loads /config/HeliumNX/cache.json and builds the catalog from it
// at once. A worker thread then rescans /switch and the installed games
// (re-reading only what changed), saves game icons to icons/<id>.jpg, and
// publishes a new catalog if anything differs. The thread ends when it is done.
#pragma once

#include <atomic>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/catalog.hpp"
#include "platform/platform.hpp"

namespace ltnx {

class Library {
public:
    explicit Library(Platform& p) : p_(p) {}
    ~Library() { stop(); }

    void start();
    void stop();  // waits for the worker
    void rescan();  // looks again for new apps and games, unless it is looking now

    const std::vector<AppEntry>& catalog() const { return catalog_; }  // main thread only
    bool hadCache() const { return hadCache_; }
    bool scanDone() const { return scanned_; }
    bool busy() const { return running_; }

    // Main thread: the names the user gave, by entry key. Used at once and for every later scan.
    void setNames(std::map<std::string, std::string> names);

    // Main thread: swaps in a newer catalog. True if it changed.
    bool poll();

    // Main thread: is emuiibo running? 1 yes, 0 no, -1 not known (yet), or asked before.
    int takeEmuiibo() { return emuiibo_.exchange(-1); }

    static std::string gameIconPath(uint64_t appId);  // SD path of a cached game icon

private:
    void work();
    void tellSystem();

    Platform& p_;
    std::vector<AppEntry> catalog_;
    std::map<std::string, std::string> names_;
    std::vector<NroItem> nros_;      // last known, worker-owned after start()
    std::vector<GameInfo> games_;
    bool hadCache_ = false;
    bool scanned_ = false;

    std::thread worker_;
    bool told_ = false;  // worker only: the log has the console and its sysmodules
    std::atomic<int> emuiibo_ {-1};
    std::atomic<bool> running_ {false};
    std::atomic<bool> stop_ {false};
    std::mutex mutex_;
    bool hasNew_ = false;
    std::vector<AppEntry> next_;
};

}  // namespace ltnx
