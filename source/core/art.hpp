// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Artwork for the home screen: a wide background, a logo and a cover per app, from SteamGridDB.
// Fetched once, one app at a time in the background, and kept at the size it is shown in
// /config/HeliumNX/art. What the user picks on the picture page wins (AppLook).
#pragma once

#include <atomic>
#include <condition_variable>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "core/catalog.hpp"
#include "core/looks.hpp"

namespace ltnx {

namespace http {
class Session;
}

constexpr int kHeroW = 1280, kHeroH = 720;    // the whole screen
constexpr int kCoverW = 304, kCoverH = 456;   // twice the largest cover on screen
constexpr int kLogoW = 640, kLogoH = 260;

struct ArtRecord {
    bool hero = false, cover = false, logo = false;  // files there
    uint64_t tried = 0;                              // Unix time it was looked up in full; 0 = not finished
    std::string game;                                // whose art it is on SteamGridDB
    int64_t backId = 0;                              // the number of the background there; 0 = not known
};
using ArtIndex = std::map<std::string, ArtRecord>;  // by entry key
bool parseArt(std::string_view json, ArtIndex& out);
std::string serializeArt(const ArtIndex& index);

class ArtStore {
public:
    struct Ask {
        std::string key, name;
        bool game = true;  // false: homebrew that may not be a game. Only a name of two words or more is looked up
        int64_t gridGame = 0;  // the game on SteamGridDB the user picked for it, and its name
        std::string gridName = {};
    };

    ArtStore(std::string sdRoot, std::function<void()> threadSetup) : sdRoot_(std::move(sdRoot)), setup_(std::move(threadSetup)) {}
    ~ArtStore();
    ArtStore(const ArtStore&) = delete;
    ArtStore& operator=(const ArtStore&) = delete;

    void load();  // reads the index; the main thread, once
    // Main thread: all apps, the most wanted first. Those that are done are skipped.
    void want(std::vector<Ask> order);
    void setEnabled(bool on);
    void rest(bool on);  // around sleep: no connection stays open
    // Main thread: true if something new arrived.
    bool poll();
    // Fetches one app (or all with an empty key) again. The pictures there are stay until there are new ones.
    void refresh(const std::string& key);
    void retry();     // there is a key now
    bool needsKey();  // there is none, or it was refused

    // The full path of a picture, empty if there is none.
    std::string file(const std::string& key, ArtKind kind) const;
    const ArtIndex& index() const { return shown_; }  // main thread
    bool busy();
    std::string status();  // "5 of 23 apps", "No key yet" and such, for Settings

private:
    enum class Trouble { None, NoKey, BadKey, Offline };
    void work();
    bool pick(Ask& out);  // with the mutex held
    bool nothingAtAll() const;  // the same; not one app has art
    // False: no answer. Try again later.
    bool fetch(const Ask& ask, http::Session& net, const std::string& key);
    void store(const std::string& key, const ArtRecord& record);

    std::string sdRoot_;
    std::function<void()> setup_;
    std::thread worker_;
    std::mutex mutex_;
    std::condition_variable cv_;
    std::atomic<bool> stop_ {false};
    std::atomic<int> generation_ {0};
    bool enabled_ = false, resting_ = false, working_ = false, changed_ = false;
    Trouble trouble_ = Trouble::None;
    std::vector<Ask> asks_;
    std::set<std::string> redo_;  // keys to fetch again although they are done
    ArtIndex index_;  // the worker's, under the mutex
    ArtIndex shown_;  // the main thread's copy
};

}  // namespace ltnx
