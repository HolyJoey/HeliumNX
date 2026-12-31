// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/play_times.hpp"

#include <chrono>
#include <cinttypes>
#include <cstdio>
#include <utility>

#include "core/fs.hpp"
#include "core/log.hpp"

namespace ltnx {
namespace {
constexpr const char* kFile = "/config/HeliumNX/playtimes.txt";
}

// One line per game: id, minutes, last time.
PlayedMap parsePlayed(std::string_view text) {
    PlayedMap all;
    while (!text.empty()) {
        const size_t end = text.find('\n');
        const std::string line(text.substr(0, end));
        text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
        uint64_t id = 0;
        Played p;
        if (std::sscanf(line.c_str(), "%16" SCNx64 " %" SCNu64 " %" SCNu64, &id, &p.minutes, &p.last) == 3 && id) all[id] = p;  // NOLINT(cert-err34-c)
    }
    return all;
}

std::string serializePlayed(const PlayedMap& all) {
    std::string text;
    for (const auto& [id, p] : all) {
        char line[64];
        std::snprintf(line, sizeof line, "%016" PRIx64 " %" PRIu64 " %" PRIu64 "\n", id, p.minutes, p.last);
        text += line;
    }
    return text;
}

PlayTimes::~PlayTimes() {
    {
        const std::lock_guard lock(mutex_);
        stop_ = true;
    }
    cv_.notify_all();
    if (worker_.joinable()) worker_.join();
}

void PlayTimes::load() {
    std::string text;
    if (fs::readFile(kFile, text, 1u << 20)) all_ = parsePlayed(text);
}

void PlayTimes::ask(std::vector<uint64_t> ids, std::string user) {
    next_ = std::move(ids);
    nextUser_ = std::move(user);
    if (!busy()) start();
}

void PlayTimes::hold(bool on) {
    if (held_ == on) return;
    {
        const std::lock_guard lock(mutex_);
        held_ = on;
    }
    cv_.notify_all();
}

void PlayTimes::start() {
    if (nextUser_ != user_) known_.clear();
    for (const uint64_t id : again_) known_.erase(id);
    again_.clear();
    std::erase_if(next_, [this](uint64_t id) { return known_.contains(id); });
    if (next_.empty() && nextUser_ == user_) return;
    gotUser_ = nextUser_;
    answered_.clear();
    got_ = gotUser_ == user_ ? all_ : PlayedMap {};  // what the system does not say stays as it was
    finished_ = false;
    worker_ = std::thread([this, ids = std::move(next_), user = gotUser_] {
        if (setup_) setup_();
        using Clock = std::chrono::steady_clock;
        const auto ms = [](Clock::duration d) { return int(std::chrono::duration_cast<std::chrono::milliseconds>(d).count()); };
        auto pause = Clock::duration::zero(), all = pause;
        for (const uint64_t id : ids) {
            {
                std::unique_lock lock(mutex_);
                if (pause > Clock::duration::zero()) cv_.wait_for(lock, pause, [this] { return stop_.load(); });
                cv_.wait(lock, [this] { return stop_ || !held_; });
            }
            if (stop_) break;
            Played p;
            const auto from = Clock::now();
            const bool known = query_(id, user, p);
            const auto took = Clock::now() - from;
            all += took;
            // As long as it took: whatever else waits for the console gets its turn.
            pause = took < std::chrono::milliseconds(20) ? Clock::duration::zero() : std::min<Clock::duration>(took, std::chrono::seconds(2));
            if (!known) continue;
            answered_.insert(id);
            if (p.minutes || p.last) got_[id] = p;
            else got_.erase(id);
        }
        if (all > std::chrono::seconds(2)) LOG("play times: the console took %d ms for %zu games", ms(all), ids.size());
        finished_ = true;
    });
    next_.clear();
}

bool PlayTimes::poll() {
    if (!finished_ || !busy()) return false;
    worker_.join();
    finished_ = false;
    const bool changed = gotUser_ != user_ || got_ != all_;
    if (changed) {
        all_ = std::move(got_);
        user_ = gotUser_;
        if (save_ && !fs::writeFileAtomic(kFile, serializePlayed(all_))) LOG("config: could not save playtimes.txt");
    }
    known_.insert(answered_.begin(), answered_.end());
    start();
    return changed;
}

const Played* PlayTimes::find(uint64_t id) const {
    const auto it = all_.find(id);
    return it == all_.end() ? nullptr : &it->second;
}

}  // namespace ltnx
