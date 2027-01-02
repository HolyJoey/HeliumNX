// Copyright (C) 2026 JhondyDario
// SPDX-License-Identifier: GPL-3.0-only
// How many achievements of each game were unlocked with Greeny (https://github.com/JhondyDario/Greeny), a separate
// homebrew. It keeps its lists and what was unlocked as text files in /config/greeny: they are only read here, and
// on another thread. Without Greeny there is nothing to read, and nothing to show.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <string_view>
#include <vector>

#include "core/side_task.hpp"

namespace ltnx {

struct GreenyCounts {
    struct Count {
        int earned = 0, total = 0;  // total 0: the game has no such list
        bool operator==(const Count&) const = default;
    };
    Count live, stamps;  // unlocked while playing; read from the save data
    bool operator==(const GreenyCounts&) const = default;
    bool any() const { return live.total || stamps.total; }
};
using GreenyMap = std::map<uint64_t, GreenyCounts>;  // by application id; only games with a list

// list: an "[id]" line before each achievement. unlocked: a line each that starts with its id, then "|".
GreenyCounts::Count countGreeny(std::string_view list, std::string_view unlocked);
GreenyMap readGreeny(const std::vector<uint64_t>& ids);

class Greeny {
public:
    explicit Greeny(std::function<void()> threadSetup) : setup_(std::move(threadSetup)) {}

    void ask(std::vector<uint64_t> ids);  // read the files of these games (again)
    void again(uint64_t at) { at_ = at; }  // the same games once more, at that time: Greeny may write a bit after a game ends
    bool poll(uint64_t now);               // true: something changed
    bool busy() const { return asked_; }
    const GreenyMap& all() const { return all_; }

private:
    void start();

    std::function<void()> setup_;
    std::vector<uint64_t> ids_;
    GreenyMap all_;
    uint64_t at_ = 0;
    bool asked_ = false, wanted_ = false;  // one runs; another has to follow it
    std::mutex mutex_;
    GreenyMap got_;  // written by task_
    SideTask task_;  // last: it ends before the rest goes
};

}  // namespace ltnx
