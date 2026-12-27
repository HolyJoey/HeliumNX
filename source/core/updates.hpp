// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Updates: a newer HeliumNX on GitHub, and newer versions of the homebrew on the card in the
// HB App Store. Looked for once a day, on a worker thread. Nothing is replaced until the user
// presses Update on it.
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "core/app_store.hpp"
#include "core/catalog.hpp"
#include "core/release.hpp"

namespace ltnx {

namespace http {
class Session;
}

struct UpdateInfo {
    int64_t checked = 0;  // Unix time of the last look that got an answer
    LauncherRelease launcher;
    std::vector<AppUpdate> apps;
    std::map<std::string, std::string> done;  // path to the version HeliumNX put there
};
std::string serializeUpdates(const UpdateInfo& u);
bool parseUpdates(std::string_view json, UpdateInfo& u);

class Updater {
public:
    enum class State { Idle, Checking, Downloading, Ready, Failed };

    // key: whose signature a new HeliumNX must have. Only the tests have another one.
    Updater(std::string sdRoot, std::string version, std::function<void()> threadSetup, const ReleaseKey& key = kReleaseKey);
    ~Updater();
    Updater(const Updater&) = delete;
    Updater& operator=(const Updater&) = delete;

    // The main thread calls all of these.
    void load();  // what was found last time
    // Is it time for today's look? Not when one just failed.
    bool due(int64_t unixNow, uint64_t now) const;
    void check(std::vector<AppEntry> apps, int64_t unixNow, uint64_t now);
    void download();  // the new HeliumNX, next to the one that runs
    void updateApp(const AppUpdate& u);
    // The app that is being updated, empty if none.
    const std::string& updating() const { return target_; }
    // It turned out that only the HB App Store can update this one.
    bool needsStore(const std::string& path) const { return needStore_.contains(path); }
    bool takeUpdated(std::string& note);  // true once after an app was updated, with what to tell
    // True once when something changed. `found`: a look ended and there is a newer HeliumNX.
    bool poll(bool& found);
    // After State::Ready, with HeliumNX's own file closed: puts the new one in its place.
    bool install();

    State state() const { return state_; }
    bool working() const { return state_ == State::Checking || state_ == State::Downloading; }
    int percent() const;
    const std::string& error() const { return error_; }
    const UpdateInfo& info() const { return info_; }
    bool hasLauncher() const;  // a newer one than this
    // What is new in the version that can be had, or in this one if it is the newest. Empty if not known.
    std::string notes() const;
    bool installed() const { return installed_; }
    // Without those that were updated since.
    std::vector<AppUpdate> apps(const std::vector<AppEntry>& catalog) const;

    static constexpr const char* kOwnFile = "/switch/HeliumNX/HeliumNX.nro";

private:
    void run(std::function<void()> job);
    void runCheck(const std::vector<AppEntry>& apps, int64_t unixNow);
    void runDownload(const LauncherRelease& r);
    void runApp(const AppUpdate& u);
    enum class Fetched : uint8_t { Ok, NoAnswer, NotWritten };
    Fetched fetch(http::Session& net, std::string url, uint64_t maxSize, const char* to);
    static const char* whyNot(Fetched f) { return f == Fetched::NotWritten ? " did not fit on the SD card." : " did not finish. Try again."; }
    void finish(State s, std::string error = {});
    std::map<std::string, std::string> storeRecords() const;

    std::string root_, version_;
    std::function<void()> setup_;
    ReleaseKey key_;
    std::thread worker_;
    std::atomic<bool> stop_ {false};
    std::atomic<int> generation_ {0};
    std::atomic<uint64_t> got_ {0}, total_ {0};
    std::mutex mutex_;  // of the ones below
    bool done_ = false, doneMoreFiles_ = false;
    State doneState_ = State::Idle;
    std::string doneError_, doneNote_;
    UpdateInfo doneInfo_;
    // Main thread.
    State state_ = State::Idle;
    std::string error_;
    UpdateInfo info_;
    std::string target_, updated_;
    std::set<std::string> needStore_;
    int shownPercent_ = -1;
    uint64_t retryAt_ = 0;
    int jumps_ = 0;  // clockJumps() at the last look: no waiting once the clock was set
    bool installed_ = false;
};

}  // namespace ltnx
