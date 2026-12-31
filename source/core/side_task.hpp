// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// One question at a time on a thread of its own, for what the console may answer late: the screen goes on
// without it. Used from one thread; what the job writes needs a lock of its own.
#pragma once

#include <chrono>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>
#include <utility>

namespace ltnx {

class SideTask {
public:
    SideTask() = default;
    ~SideTask() {
        if (thread_.joinable()) thread_.join();
    }
    SideTask(const SideTask&) = delete;
    SideTask& operator=(const SideTask&) = delete;

    // False: the last one still waits for its answer.
    bool start(std::function<void()> job) {
        if (!done()) return false;
        if (thread_.joinable()) thread_.join();
        done_ = false;
        thread_ = std::thread([this, job = std::move(job)] {
            job();
            const std::lock_guard lock(mutex_);
            done_ = true;
            cv_.notify_all();
        });
        return true;
    }
    bool done() {
        const std::lock_guard lock(mutex_);
        return done_;
    }
    bool wait(int ms) {  // true: it is done
        std::unique_lock lock(mutex_);
        return cv_.wait_for(lock, std::chrono::milliseconds(ms), [this] { return done_; });
    }

private:
    std::mutex mutex_;
    std::condition_variable cv_;
    bool done_ = true;
    std::thread thread_;
};

}  // namespace ltnx
