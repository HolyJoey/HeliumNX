// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Plays the sound effects through the console's audio renderer. It mixes them itself: no thread of
// ours while they play, and it is stopped when there is nothing to hear.
#pragma once

#include <switch.h>

#include <array>
#include <atomic>
#include <string>
#include <thread>

#include "core/sounds.hpp"

namespace ltnx {

class SoundPlayer {
public:
    SoundPlayer() = default;
    SoundPlayer(const SoundPlayer&) = delete;
    SoundPlayer& operator=(const SoundPlayer&) = delete;
    ~SoundPlayer() { close(); }

    // On a thread of its own, so that nothing waits for it. Until it is ready there is no sound.
    void open(const std::string& path);
    void close();
    void play(Sound s, float gain, u64 now);
    void tick(u64 now);  // now and then

private:
    void load(const std::string& path);
    static constexpr int kVoices = 6;

    std::thread loader_;
    std::atomic<bool> ready_ {false};
    bool opened_ = false, audren_ = false, driver_ = false, running_ = false;
    AudioDriver drv_ {};
    std::array<AudioDriverWaveBuf, kVoices> bufs_ {};
    void* pool_ = nullptr;
    size_t bytes_ = 0;
    u64 until_ = 0;  // the last sound is over then
};

}  // namespace ltnx
