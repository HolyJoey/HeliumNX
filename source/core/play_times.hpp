// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// How long each game was played, from the system's records. Right after a restart the console takes
// seconds to tell, so it is asked in the background; until then the times from before show.
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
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
    void ask(std::vector<uint64_t> ids, std::string user = {});  // look them up again; no user: of everyone together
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
    std::atomic<bool> stop_ {false}, finished_ {false};
    PlayedMap got_;  // the worker's until finished_
};

}  // namespace ltnx
