// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/status_poller.hpp"

#include <chrono>

namespace ltnx {

void StatusPoller::start(int periodMs) {
    periodMs_ = periodMs;
    worker_ = std::thread([this] {
        p_.setupWorkerThread(0);
        work();
    });
}

void StatusPoller::stop() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stop_ = true;
    }
    cv_.notify_all();
    if (worker_.joinable()) worker_.join();
}

void StatusPoller::refresh() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        wake_ = true;
    }
    cv_.notify_all();
}

bool StatusPoller::poll(SystemStatus& out) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!fresh_) return false;
    fresh_ = false;
    out = latest_;
    return true;
}

void StatusPoller::work() {
    for (;;) {
        const bool rest = p_.inBackground();  // a game is on screen: leave the system alone
        if (rest) p_.watchOver();
        SystemStatus st = rest ? SystemStatus {} : p_.readStatus();
        std::unique_lock<std::mutex> lock(mutex_);
        if (!rest && !(st == latest_)) {
            latest_ = std::move(st);
            fresh_ = true;
        }
        cv_.wait_for(lock, std::chrono::milliseconds(periodMs_), [this] { return stop_ || wake_; });
        if (stop_) return;
        wake_ = false;
    }
}

}  // namespace ltnx
