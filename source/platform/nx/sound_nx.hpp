// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Plays the sound effects through the console's audio renderer. It mixes them itself: no thread of
// ours while they play, and it is stopped when there is nothing to hear.
#pragma once

#include <switch.h>

#include <array>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>

#include "core/music.hpp"
#include "core/sounds.hpp"

namespace ltnx {

// The other way to play, only while somebody watches through Switch Frame Tap. What HeliumNX plays through the
// audio renderer is recorded as the game's sound, so the recorder of the HOME menu heard nothing. What goes out
// through audout is recorded as ours (measured on 22.1.0). It needs a thread, which sleeps while it is quiet.
// Background music always goes this way.
class SoundOut {
public:
    SoundOut() = default;
    SoundOut(const SoundOut&) = delete;
    SoundOut& operator=(const SoundOut&) = delete;
    ~SoundOut() { close(); }

    void want(bool on);  // stays ready until it is not wanted any more
    bool play(const s16* samples, int count, float gain);  // false: not possible
    void setMusic(std::vector<Song> songs, bool shuffle);
    void playMusic(bool on, float gain);
    void cutMusic() { music_.cut(); }
    void close();

private:
    void begin();
    void wakeUp();
    void run();
    bool busy() const { return mixer_.busy() || music_.audible(); }
    std::thread thread_;
    std::mutex lock_;
    std::condition_variable changed_;
    SoundMixer mixer_;
    MusicPlayer music_;
    bool wanted_ = false, quit_ = false;
    std::atomic<bool> failed_ {false};
};

class SoundPlayer {
public:
    SoundPlayer() = default;
    SoundPlayer(const SoundPlayer&) = delete;
    SoundPlayer& operator=(const SoundPlayer&) = delete;
    ~SoundPlayer() { close(); }

    // On a thread of its own, so that nothing waits for it. Until it is ready there is no sound.
    void open(const std::string& path);
    void close();
    void play(SoundClip clip, float gain, u64 now);
    void tick(u64 now, bool watched, bool front);  // now and then; watched: through Switch Frame Tap
    void setMusic(std::vector<Song> songs, bool shuffle) { out_.setMusic(std::move(songs), shuffle); }
    void playMusic(bool on, float gain) { out_.playMusic(on, gain); }
    void rest();  // stops the audio now: before a game replaces HeliumNX

private:
    void load(const std::string& path);
    void stopSoon(bool front);
    static constexpr int kVoices = 6;

    std::thread loader_, stopper_;
    std::atomic<bool> ready_ {false}, stopping_ {false};  // stopping_: the renderer is the stopper's
    bool opened_ = false, audren_ = false, driver_ = false, running_ = false, watched_ = false;
    SoundOut out_;
    AudioDriver drv_ {};
    std::array<AudioDriverWaveBuf, kVoices> bufs_ {};
    void* pool_ = nullptr;
    size_t bytes_ = 0;
    u64 until_ = 0;  // the last sound is over then
};

}  // namespace ltnx
