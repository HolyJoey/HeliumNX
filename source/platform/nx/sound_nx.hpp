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

// The other way to play, for background music and for everything as the HOME menu. Some games take the console's
// audio down (2162-0002) when the HOME menu has an audio renderer open while they run, even one that is stopped
// (issue 30). And what goes out through audout is what Switch Frame Tap records as the HOME menu's (measured on
// 22.1.0). It needs a thread, which sleeps while it is quiet. Behind a game it is closed.
class SoundOut {
public:
    SoundOut() = default;
    SoundOut(const SoundOut&) = delete;
    SoundOut& operator=(const SoundOut&) = delete;
    ~SoundOut() { close(); }

    void want(bool on);  // stays ready until it is not wanted any more
    void setFront(bool on);  // false: a game is in front, let go of the audio
    bool play(const s16* samples, int count, float gain);  // false: not possible
    void setMusic(std::vector<Song> songs, bool shuffle);
    void playMusic(bool on, float gain);
    void cutMusic() { music_.cut(); }
    void nextSong() { music_.skip(); }
    std::string currentSong() const { return music_.current(); }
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
    bool wanted_ = false, quit_ = false, front_ = true;
    std::atomic<bool> failed_ {false};
};

class SoundPlayer {
public:
    SoundPlayer() = default;
    SoundPlayer(const SoundPlayer&) = delete;
    SoundPlayer& operator=(const SoundPlayer&) = delete;
    ~SoundPlayer() { close(); }

    // On a thread of its own, so that nothing waits for it. Until it is ready there is no sound.
    // homeMenu: never opens the audio renderer, see SoundOut.
    void open(const std::string& path, bool homeMenu);
    void close();
    void play(SoundClip clip, float gain, u64 now);
    void tick(u64 now, bool watched, bool front);  // now and then; watched: through Switch Frame Tap
    void setMusic(std::vector<Song> songs, bool shuffle) { out_.setMusic(std::move(songs), shuffle); }
    void playMusic(bool on, float gain) { out_.playMusic(on, gain); }
    void nextSong() { out_.nextSong(); }
    std::string currentSong() const { return out_.currentSong(); }
    void rest();  // stops the audio now: before a game replaces HeliumNX

private:
    void load(const std::string& path);
    void stopSoon(bool front);
    static constexpr int kVoices = 6;

    std::thread loader_, stopper_;
    std::atomic<bool> ready_ {false}, stopping_ {false};  // stopping_: the renderer is the stopper's
    bool opened_ = false, audren_ = false, driver_ = false, running_ = false, watched_ = false, homeMenu_ = false;
    SoundOut out_;
    AudioDriver drv_ {};
    std::array<AudioDriverWaveBuf, kVoices> bufs_ {};
    void* pool_ = nullptr;
    size_t bytes_ = 0;
    u64 until_ = 0;  // the last sound is over then
};

}  // namespace ltnx
