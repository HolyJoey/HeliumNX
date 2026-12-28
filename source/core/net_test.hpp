// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// The connection test of Settings > Internet: is there an answer, and how fast does a file come in?
// Uses the servers HeliumNX already talks to, never Nintendo's.
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <thread>

namespace ltnx {

class NetTest {
public:
    ~NetTest() { stop(); }
    void start(std::function<void()> threadSetup);
    void stop();
    void cancel() { stop_ = true; }  // does not wait for it, and there is no result
    // What to show: empty when it never ran, or the clock was set since.
    std::string text();
    bool busy() const { return worker_.joinable(); }

private:
    void work();
    std::thread worker_;
    std::atomic<bool> stop_ {false}, done_ {false};
    std::atomic<int> generation_ {0};
    std::string result_;  // the worker's until done_
    int jumps_ = 0;       // clockJumps() at its end, also the worker's
};

// "Works: 34 Mbit/s, answers in 120 ms"
std::string netTestText(bool answered, uint64_t answerMs, uint64_t bytes, uint64_t loadMs);

}  // namespace ltnx
