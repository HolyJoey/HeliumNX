// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Reads SystemStatus every few seconds on a worker thread (PLAN: slow values
// are polled off the main thread, never every frame).
#pragma once

#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>

#include "platform/platform.hpp"

namespace ltnx {

class StatusPoller {
public:
    explicit StatusPoller(Platform& p) : p_(p) {}
    ~StatusPoller() { stop(); }

    void start(int periodMs = 5000);
    void stop();
    // True when a new reading differs from the last one returned.
    bool poll(SystemStatus& out);
    // Ask for a reading now (after changing Wi-Fi, for example).
    void refresh();
    void rest(bool on);  // around sleep: nothing is read
    // On this worker, once it does not rest. rest(true) waits for one that is running.
    void soon(std::function<void()> job);

private:
    void work();
    void runJob();

    Platform& p_;
    std::thread worker_;
    std::mutex mutex_;
    std::mutex running_;  // held by a job; before mutex_
    std::function<void()> job_;
    std::condition_variable cv_;
    bool stop_ = false, wake_ = false, resting_ = false, fresh_ = false;
    int periodMs_ = 5000;
    SystemStatus latest_;
};

}  // namespace ltnx
