// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/net_test.hpp"
#include "core/i18n.hpp"

#include <chrono>
#include <cstdio>
#include <utility>

#include "core/clock.hpp"
#include "core/http.hpp"
#include "core/log.hpp"

namespace ltnx {
namespace {

constexpr const char* kAnswer = "https://api.github.com/zen";                      // a few words
constexpr const char* kFile = "https://switch.cdn.fortheusers.org/repo.json";      // the HB App Store's list, about 1 MB

uint64_t nowMs() {
    using namespace std::chrono;
    return uint64_t(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

}  // namespace

std::string netTestText(bool answered, uint64_t answerMs, uint64_t bytes, uint64_t loadMs) {
    if (!answered && !bytes) return tr("No answer from the internet");
    std::string s = "Works";
    char b[48];
    if (bytes && loadMs) {
        const double mbit = double(bytes) * 8 / 1000 / double(loadMs);
        std::snprintf(b, sizeof b, mbit < 10 ? ": %.1f Mbit/s" : ": %.0f Mbit/s", mbit);
        s += b;
    }
    if (answered) s += (bytes ? tr(", answers in ") : tr(": answers in ")) + std::to_string(answerMs) + tr(" ms");
    return s;
}

void NetTest::start(std::function<void()> threadSetup) {
    if (busy()) return;
    done_ = stop_ = false;
    worker_ = std::thread([this, setup = std::move(threadSetup)] {
        if (setup) setup();
        work();
        done_ = true;
    });
}

void NetTest::stop() {
    stop_ = true;
    if (worker_.joinable()) worker_.join();
}

std::string NetTest::text() {
    if (busy()) {
        if (!done_) return "Testing\xE2\x80\xA6";
        worker_.join();
    }
    return jumps_ == clockJumps() ? result_ : "";
}

void NetTest::work() {
    http::Session net;
    net.allowSeconds(15);
    // The first request opens the connection, the second is the answer time.
    net.get(kAnswer, "", 64 * 1024, generation_, 0, stop_);
    uint64_t t = nowMs();
    const bool answered = !stop_ && net.get(kAnswer, "", 64 * 1024, generation_, 0, stop_).status != 0;
    const uint64_t answerMs = nowMs() - t;
    uint64_t bytes = 0, loadMs = 0;
    if (!stop_) {
        t = nowMs();
        const auto file = net.get(kFile, "", 16 * 1024 * 1024, generation_, 0, stop_);
        loadMs = nowMs() - t;
        if (file.status == 200) bytes = file.body.size();
    }
    jumps_ = clockJumps();
    result_ = netTestText(answered, answerMs, bytes, loadMs);
    if (!answered && !bytes) result_ = http::noAnswer(result_);
    if (stop_) result_ = "";
    LOG("connection test: %s", stop_ ? "stopped" : result_.c_str());
}

}  // namespace ltnx
