// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// "Sync now" of Settings > Date and time: asks a time server (NTP), Cloudflare's and else Google's, never
// Nintendo's. Needs no certificate, so it also works when the date is years off.
#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <thread>

namespace ltnx {

using NtpPacket = std::array<uint8_t, 48>;
// A question; `mark` comes back in the answer to it.
NtpPacket ntpQuestion(uint64_t mark);
// The Unix time in an answer of `size` bytes; 0 when it is not a good answer to our question.
uint64_t ntpTime(const NtpPacket& answer, size_t size, uint64_t mark);

class TimeSync {
public:
    ~TimeSync() { stop(); }
    // `set` gets the Unix time, on the worker thread: false when the console refuses it.
    void start(std::function<void()> threadSetup, std::function<bool(uint64_t)> set);
    void stop();
    // What to show: empty when it never ran.
    std::string text();
    bool busy() const { return worker_.joinable(); }
    bool known() const { return known_; }  // a server answered

private:
    void work(const std::function<bool(uint64_t)>& set);
    std::thread worker_;
    std::atomic<bool> stop_ {false}, done_ {false}, known_ {false};
    std::string result_;  // the worker's until done_
};

}  // namespace ltnx
