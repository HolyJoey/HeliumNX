// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// The console's screenshots on the SD card. An emuMMC keeps its own, in its own Nintendo folder.
// Read only.
#pragma once

#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace ltnx {

struct Album {
    std::string name;  // "emuMMC" or "sysMMC"
    std::string path;  // on the SD card
};
// The Nintendo folder an emummc.ini names, as an SD path. Empty if it names none.
std::string emummcFolder(std::string_view ini);
// Those that are on the card, first the one of the system that runs now.
std::vector<Album> findAlbums(const std::string& sdRoot, bool emummc);

struct Shot {
    std::string path;   // on the SD card
    std::string stamp;  // "20261224070512", when it was taken
};
struct ShotList {
    std::vector<Shot> shots;  // newest first
    std::vector<Shot> videos;  // the same; only a phone can show them
};
ShotList listShots(const std::string& sdRoot, const std::string& album, const std::atomic<bool>& stop);

// Lists an album on a worker thread: there can be thousands.
class ShotFinder {
public:
    ShotFinder(std::string sdRoot, std::function<void()> threadSetup) : root_(std::move(sdRoot)), setup_(std::move(threadSetup)) {}
    ~ShotFinder() { stop(); }
    ShotFinder(const ShotFinder&) = delete;
    ShotFinder& operator=(const ShotFinder&) = delete;

    void start(const std::string& album);
    void stop();
    bool working() const { return working_; }
    bool poll(ShotList& out);  // true once, when it is done

private:
    std::string root_;
    std::function<void()> setup_;
    std::thread worker_;
    std::atomic<bool> stop_ {false}, done_ {false};
    bool working_ = false;  // main thread
    ShotList found_;        // the worker's until done_
};

}  // namespace ltnx
