// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Sound effects: which one goes with what just happened, and where it is in the file.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ltnx {

enum class Sound : uint8_t { Move, Edge, Tab, Open, Back, On, Off, Unlock, Notice, Error, Start, None };

constexpr const char* kSoundFile = "sounds/home.wav";  // in romfs: mono, 16 bit, 24 kHz, 44 bytes of header
constexpr int kSoundRate = 24000, kWavHeader = 44;

struct SoundClip {
    int from = 0, count = 0;  // in samples
};
SoundClip soundClip(Sound s, int style);
const std::vector<std::string>& soundStyles();  // "Default", "8-bit", "DnB": all in the one file, so that another one is there at once
const char* soundName(Sound s);
const std::vector<int>& soundVolumes();  // the steps, in percent
float soundGain(int percent);            // what the samples are multiplied with

// One round of input, and what the page did with it.
struct SoundMoment {
    uint32_t down = 0;      // buttons
    bool tapped = false;    // a finger was lifted where it came down
    bool reacted = false;   // the page has something new to show
    bool opened = false, closed = false;  // another page, or back from it
    int flipped = -1;       // a switch: 1 on, 0 off, -1 none
};
Sound soundOf(const SoundMoment& m);

// Mixes the sounds itself, to 48 kHz stereo. Only for Switch Frame Tap: see SoundOut.
class SoundMixer {
public:
    static constexpr int kRate = 48000;
    void play(const int16_t* samples, int count, float gain);  // the samples have to stay
    bool busy() const { return !voices_.empty(); }
    void mix(int16_t* out, int frames);

private:
    static constexpr size_t kMost = 6;
    struct Voice {
        const int16_t* samples;
        int count, at;  // at: in samples of the result
        float gain;
    };
    std::vector<Voice> voices_;
};

// Holding a direction at the end of a row says so once, not twelve times a second.
class SoundGate {
public:
    Sound pass(Sound s, uint64_t now);

private:
    uint64_t edgeAt_ = 0;
};

}  // namespace ltnx
