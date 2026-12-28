// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Songs from a phone: its page sends MP3 files in parts, and they go straight to the SD card.
#pragma once

#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string>
#include <string_view>

namespace ltnx {

constexpr size_t kSongPart = 1024 * 1024;
constexpr uint64_t kMostSong = 300 * uint64_t(1024) * 1024;

std::string musicPage(const std::string& token);
// A name for the SD card from the name a phone gives. Empty: not an MP3.
std::string songFileName(std::string_view name);

class MusicUpload {
public:
    MusicUpload() = default;
    MusicUpload(const MusicUpload&) = delete;
    MusicUpload& operator=(const MusicUpload&) = delete;
    ~MusicUpload() { drop(); }

    // The page's thread. The answer: "ok <where to go on>", "done", or "error <why>".
    std::string part(const std::string& name, uint64_t size, uint64_t at, std::string_view data);
    void drop();  // forgets what is not complete

    bool takeNew(std::string& name);  // main thread: a song came in

private:
    std::string finish();
    FILE* file_ = nullptr;
    std::string name_, last_;
    uint64_t size_ = 0, at_ = 0;
    std::mutex mutex_;
    std::string new_;
};

}  // namespace ltnx
