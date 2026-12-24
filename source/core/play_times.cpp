// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/play_times.hpp"

#include <cinttypes>
#include <cstdio>

#include "core/fs.hpp"
#include "core/log.hpp"

namespace ltnx {
namespace {
constexpr const char* kFile = "/config/HolyLauncher/playtimes.txt";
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
    stop_ = true;
    if (worker_.joinable()) worker_.join();
}

void PlayTimes::load() {
    std::string text;
    if (fs::readFile(kFile, text, 1u << 20)) all_ = parsePlayed(text);
}

void PlayTimes::ask(std::vector<uint64_t> ids) {
    next_ = std::move(ids);
    if (!busy()) start();
}

void PlayTimes::start() {
    if (next_.empty()) return;
    got_ = all_;  // what the system does not say stays as it was
    finished_ = false;
    worker_ = std::thread([this, ids = std::move(next_)] {
        if (setup_) setup_();
        for (const uint64_t id : ids) {
            if (stop_) break;
            Played p;
            if (!query_(id, p)) continue;
            if (p.minutes || p.last) got_[id] = p;
            else got_.erase(id);
        }
        finished_ = true;
    });
    next_.clear();
}

bool PlayTimes::poll() {
    if (!finished_ || !busy()) return false;
    worker_.join();
    finished_ = false;
    const bool changed = got_ != all_;
    if (changed) {
        all_ = std::move(got_);
        if (!fs::writeFileAtomic(kFile, serializePlayed(all_))) LOG("config: could not save playtimes.txt");
    }
    start();
    return changed;
}

const Played* PlayTimes::find(uint64_t id) const {
    const auto it = all_.find(id);
    return it == all_.end() ? nullptr : &it->second;
}

}  // namespace ltnx
