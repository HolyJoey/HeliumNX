// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Updates: a newer HolyLauncher on GitHub, and newer versions of the homebrew on the card in the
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

#include "core/catalog.hpp"

namespace ltnx {

namespace http {
class Session;
}

// Is `latest` newer than `installed`? False when the two cannot be compared (a date and a number, no digits).
// "4.01" and "4.0.1" are the same: homebrew often says it differently in the store and in the app.
bool newerVersion(std::string_view latest, std::string_view installed);

struct LauncherRelease {
    std::string version, url, sha256;
    uint64_t size = 0;
    std::string notes;  // what is new, by releaseNotes()
};
// The text of a release on GitHub as plain lines: "# " starts a heading, "- " a point. Without what comes
// from "Install" on, links, pictures and other marks.
std::string releaseNotes(std::string_view markdown);
// The answer of GitHub's releases/latest. False if it holds no HolyLauncher.nro with a checksum.
bool parseRelease(std::string_view json, LauncherRelease& out);

struct AppUpdate {
    std::string path, name, version;  // the homebrew on the card, and the version in the store
    std::string package, md5, file;   // the store's package, its checksum, and the app in it
};
// The homebrew in `apps` that the store's list has a newer version of, by name. `installed` is what
// the store itself noted when it installed something: package name to version.
// The package of `u`: its app, out of a zip that is what the store says it is.
enum class Unpacked { Ok, Damaged, MoreFiles };  // MoreFiles: it has files for elsewhere on the card too
Unpacked unpackApp(std::string_view zip, const AppUpdate& u, std::string& nro);
bool parseStore(std::string_view json, const std::vector<AppEntry>& apps, const std::map<std::string, std::string>& installed,
                std::vector<AppUpdate>& out);

struct UpdateInfo {
    int64_t checked = 0;  // Unix time of the last look that got an answer
    LauncherRelease launcher;
    std::vector<AppUpdate> apps;
    std::map<std::string, std::string> done;  // path to the version HolyLauncher put there
};
std::string serializeUpdates(const UpdateInfo& u);
bool parseUpdates(std::string_view json, UpdateInfo& u);

class Updater {
public:
    enum class State { Idle, Checking, Downloading, Ready, Failed };

    Updater(std::string sdRoot, std::string version, std::function<void()> threadSetup);
    ~Updater();
    Updater(const Updater&) = delete;
    Updater& operator=(const Updater&) = delete;

    // The main thread calls all of these.
    void load();  // what was found last time
    // Is it time for today's look? Not when one just failed.
    bool due(int64_t unixNow, uint64_t now) const;
    void check(std::vector<AppEntry> apps, int64_t unixNow, uint64_t now);
    void download();  // the new HolyLauncher, next to the one that runs
    void updateApp(const AppUpdate& u);
    // The app that is being updated, empty if none.
    const std::string& updating() const { return target_; }
    // It turned out that only the HB App Store can update this one.
    bool needsStore(const std::string& path) const { return needStore_.contains(path); }
    bool takeUpdated(std::string& name);  // true once after an app was updated
    // True once when something changed. `found`: a look ended and there is a newer HolyLauncher.
    bool poll(bool& found);
    // After State::Ready, with HolyLauncher's own file closed: puts the new one in its place.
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

    static constexpr const char* kOwnFile = "/switch/HolyLauncher/HolyLauncher.nro";

private:
    void run(std::function<void()> job);
    void runCheck(const std::vector<AppEntry>& apps, int64_t unixNow);
    void runDownload(const LauncherRelease& r);
    void runApp(const AppUpdate& u);
    void finish(State s, std::string error = {});
    std::map<std::string, std::string> storeRecords() const;

    std::string root_, version_;
    std::function<void()> setup_;
    std::thread worker_;
    std::atomic<bool> stop_ {false};
    std::atomic<int> generation_ {0};
    std::atomic<uint64_t> got_ {0}, total_ {0};
    std::mutex mutex_;  // of the ones below
    bool done_ = false, doneMoreFiles_ = false;
    State doneState_ = State::Idle;
    std::string doneError_;
    UpdateInfo doneInfo_;
    // Main thread.
    State state_ = State::Idle;
    std::string error_;
    UpdateInfo info_;
    std::string target_, targetName_, updated_;
    std::set<std::string> needStore_;
    int shownPercent_ = -1;
    uint64_t retryAt_ = 0;
    bool installed_ = false;
};

}  // namespace ltnx
