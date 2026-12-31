// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Background music: HeliumNX's own songs and the user's MP3 files. One song is open at a time, read and
// decoded in small pieces on a thread of its own, about a second ahead of what is heard.
#pragma once

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/config.hpp"

namespace ltnx {

struct Song {
    std::string name;
    std::string path;         // the real one
    double from = 0, to = 0;  // seconds: the part that goes round without a seam. 0, 0: the whole file, once
    bool operator==(const Song&) const = default;
};

constexpr const char* kMusicFolder = "/config/HeliumNX/music";
// folder: with our own ones, from romfs.
std::vector<Song> ownSongs(const std::string& folder);
// The MP3 files in a folder, by name. Without the ending in their name.
std::vector<Song> songsIn(const std::string& folder);
bool isSongFile(const std::string& name);
// What to play. one: the name of the song for kMusicOne; not there: the first one.
std::vector<Song> pickSongs(const std::vector<Song>& ours, const std::vector<Song>& mine, int mode, const std::string& one);

// An MP3 file as 48 kHz stereo.
class Mp3Reader {
public:
    static constexpr int kRate = 48000;
    Mp3Reader();
    ~Mp3Reader();
    Mp3Reader(const Mp3Reader&) = delete;
    Mp3Reader& operator=(const Mp3Reader&) = delete;

    bool open(const std::string& path);  // false: not there, or no music in it
    void close();
    void rest();  // lets go of the file. read() opens it again where it was
    // The next piece, both sides, replacing what is in `out`. False at the end.
    bool read(std::vector<int16_t>& out);

private:
    struct Decoder;
    bool fill();
    bool frame();
    std::unique_ptr<Decoder> dec_;
    std::string path_;
    FILE* file_ = nullptr;
    long at_ = 0;  // how far the file was read
    std::vector<uint8_t> in_;
    size_t used_ = 0;
    std::vector<int16_t> pcm_;  // of the last frame, both sides
    int rate_ = 0;
    double step_ = 1, pos_ = 0;
    std::array<std::array<float, 4>, 2> last_ {};  // the samples around where it is
};

// Is there music in it? For a file that came from a phone.
bool isMusic(const std::string& path);

class MusicPlayer {
public:
    MusicPlayer() = default;
    MusicPlayer(const MusicPlayer&) = delete;
    MusicPlayer& operator=(const MusicPlayer&) = delete;
    ~MusicPlayer() { close(); }

    void setup(void (*thread)()) { setup_ = thread; }  // what its thread does first
    // Goes on with the song that plays if it is in the new list.
    void set(std::vector<Song> songs, bool shuffle);
    void play(bool on, float gain);  // fades, and goes on where it was
    void skip();                     // to the next song
    void cut();                      // silent at once: a game starts
    void close();

    // The thread that plays:
    bool audible() const { return (playing_ && !nothing_) || heard_; }
    void add(int16_t* out, int frames);  // mixes itself into 48 kHz stereo

    bool ready() const { return !low_; }
    std::string current() const;  // the name of the song that is open

private:
    static constexpr size_t kRing = 65536;  // frames: 1.4 s
    void work();
    void next(bool first);
    void forget();
    bool more(std::vector<int16_t>& piece);

    void (*setup_)() = nullptr;
    std::thread thread_;
    mutable std::mutex lock_;  // songs_ to gain_
    std::condition_variable wake_;
    std::vector<Song> songs_;
    bool shuffle_ = false, fresh_ = false, skip_ = false, quit_ = false;
    std::string now_;
    std::atomic<bool> playing_ {false}, heard_ {false}, nothing_ {true};  // nothing_: no song that can be played
    std::atomic<bool> low_ {true};  // half of what was read ahead is gone
    std::atomic<float> gain_ {0};

    std::mutex ringLock_;
    std::vector<int16_t> ring_;
    size_t head_ = 0, count_ = 0;  // in frames
    float level_ = 0;

    // Its thread only.
    std::vector<Song> list_;
    std::vector<size_t> order_;
    size_t turn_ = 0;
    bool mixed_ = false;
    Song song_;
    Mp3Reader reader_;
    bool open_ = false;
    uint64_t done_ = 0;  // frames of this song that were read
    int rounds_ = 0;
    uint32_t seed_ = 0;
};

}  // namespace ltnx
