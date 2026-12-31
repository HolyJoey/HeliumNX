// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// How long each game was played, from the system's records. Right after a restart the console takes
// seconds to tell, so it is asked in the background; until then the times from before show.
// With many games it can be busy with that for minutes, and answers nothing else in the meantime (issue 30): so
// each game is asked once, with pauses, and not while something else is wanted from it.
#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace ltnx {

struct Played {
    uint64_t minutes = 0, last = 0;  // last: Unix time
    bool operator==(const Played&) const = default;
};
using PlayedMap = std::map<uint64_t, Played>;  // by application id; without those never played

PlayedMap parsePlayed(std::string_view text);
std::string serializePlayed(const PlayedMap& all);

class PlayTimes {
public:
    // False: the system did not say. Called on the worker.
    using Query = std::function<bool(uint64_t appId, const std::string& user, Played& out)>;
    // save: keep them in playtimes.txt
    PlayTimes(std::function<void()> threadSetup, Query query, bool save = true) : setup_(std::move(threadSetup)), query_(std::move(query)), save_(save) {}
    ~PlayTimes();
    PlayTimes(const PlayTimes&) = delete;
    PlayTimes& operator=(const PlayTimes&) = delete;

    // All on the main thread.
    void load();                          // the times from before
    void ask(std::vector<uint64_t> ids, std::string user = {});  // those not known since the start; no user: of everyone together
    void again(uint64_t id) { again_.insert(id); }  // it was played: the next ask() is about it too
    void hold(bool on);                   // the console is needed for something else
    bool held() const { return held_; }
    bool poll();                          // true: something changed
    const std::string& user() const { return user_; }  // whose times find() gives
    bool busy() const { return worker_.joinable(); }
    const Played* find(uint64_t id) const;  // null: never played, or not known yet

private:
    void start();

    std::function<void()> setup_;
    Query query_;
    PlayedMap all_;
    std::vector<uint64_t> next_;  // asked while the worker was busy
    std::string user_, nextUser_, gotUser_;
    bool save_;
    std::thread worker_;
    std::atomic<bool> stop_ {false}, finished_ {false}, held_ {false};
    std::mutex mutex_;  // for cv_
    std::condition_variable cv_;
    std::set<uint64_t> known_, again_;  // answered since the start, for user_; played since
    PlayedMap got_;  // the worker's until finished_, as the next one
    std::set<uint64_t> answered_;
};

}  // namespace ltnx
