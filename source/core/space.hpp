// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// How much room an app takes, for the home screen. Looked up when an app is selected, once.
// Games: the system knows. Homebrew: everything in its folder, counted in the background.
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <thread>

#include "core/catalog.hpp"

namespace ltnx {

struct AppSpace {
    bool known = false;
    uint64_t console = 0, sd = 0;
};

// The bytes of a homebrew: its folder with all below it. Only the .nro itself when it is in
// /switch or shares its folder with other apps. False: stopped, or not there.
bool homebrewSpace(const std::string& sdRoot, const std::string& nroPath, const std::atomic<bool>& stop, uint64_t& bytes);

class SpaceFinder {
public:
    using GameSpace = std::function<bool(uint64_t appId, AppSpace& out)>;
    SpaceFinder(std::string sdRoot, std::function<void()> threadSetup, GameSpace game)
        : sdRoot_(std::move(sdRoot)), setup_(std::move(threadSetup)), game_(std::move(game)) {}
    ~SpaceFinder();
    SpaceFinder(const SpaceFinder&) = delete;
    SpaceFinder& operator=(const SpaceFinder&) = delete;

    // All on the main thread.
    void ask(const AppEntry* e, uint64_t now);  // the selected app; null: none
    bool poll(uint64_t now);                    // true: something new to show
    int wakeMs() const;                         // when to poll again, -1 = no need
    const AppSpace* find(const AppEntry& e) const;  // null: not looked up yet
    void clear();                               // the apps changed

private:
    void stopWorker();

    std::string sdRoot_;
    std::function<void()> setup_;
    GameSpace game_;
    std::map<std::string, AppSpace> done_;  // by entry key
    std::string wanted_, counting_;
    AppEntry entry_;
    uint64_t since_ = 0;
    std::thread worker_;
    std::atomic<bool> stop_ {false}, finished_ {false};
    AppSpace result_;  // the worker's until finished_
};

}  // namespace ltnx
