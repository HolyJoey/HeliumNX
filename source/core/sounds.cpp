// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/sounds.hpp"

#include <algorithm>
#include <array>

#include "platform/platform.hpp"

namespace ltnx {
namespace {

constexpr size_t kCount = size_t(Sound::None);
using Clips = std::array<SoundClip, kCount>;
constexpr std::array<Clips, 3> kClips {{  // as in soundStyles()
    {{
        {0, 4211},  // move
        {4691, 6677},  // edge
        {11848, 7261},  // tab
        {19589, 9769},  // open
        {29838, 6783},  // back
        {37101, 9514},  // on
        {47095, 10039},  // off
        {57614, 22704},  // unlock
        {80798, 21381},  // notice
        {102659, 22338},  // error
        {125477, 46800},  // start
    }},
    {{
        {172757, 6354},  // move
        {179591, 12522},  // edge
        {192593, 5043},  // tab
        {198116, 5245},  // open
        {203841, 6547},  // back
        {210868, 3561},  // on
        {214909, 3568},  // off
        {218957, 11128},  // unlock
        {230565, 11350},  // notice
        {242395, 9560},  // error
        {252435, 15589},  // start
    }},
    {{
        {268504, 6736},  // move
        {275720, 14435},  // edge
        {290635, 15693},  // tab
        {306808, 20630},  // open
        {327918, 18529},  // back
        {346927, 18863},  // on
        {366270, 19587},  // off
        {386337, 26460},  // unlock
        {413277, 28312},  // notice
        {442069, 26659},  // error
        {469208, 35177},  // start
    }},
}};
constexpr std::array<const char*, kCount> kNames {"move", "edge", "tab", "open", "back", "on", "off", "unlock", "notice", "error", "start"};
constexpr uint32_t kWays = BtnUp | BtnDown | BtnLeft | BtnRight;

}  // namespace

SoundClip soundClip(Sound s, int style) { return s < Sound::None && style >= 0 && style < int(kClips.size()) ? kClips[size_t(style)][size_t(s)] : SoundClip {}; }
const char* soundName(Sound s) { return s < Sound::None ? kNames[size_t(s)] : "none"; }

const std::vector<std::string>& soundStyles() {
    static const std::vector<std::string> all {"Default", "8-bit", "DnB"};
    return all;
}

const std::vector<int>& soundVolumes() {
    static const std::vector<int> all {10, 20, 30, 40, 50, 60, 80, 100};
    return all;
}

float soundGain(int percent) { return float(percent) / 100 * 1.6f; }

Sound soundOf(const SoundMoment& m) {
    if (m.flipped >= 0) return m.flipped ? Sound::On : Sound::Off;
    if (m.closed) return Sound::Back;
    if (m.opened) return Sound::Open;
    if (!m.reacted) return m.down & kWays ? Sound::Edge : Sound::None;
    if (m.down & BtnB) return Sound::Back;
    if (m.down & (BtnZL | BtnZR | BtnL | BtnR)) return Sound::Tab;
    if (m.down & kWays) return Sound::Move;
    if (m.down) return Sound::Open;
    return m.tapped ? Sound::Move : Sound::None;
}

void SoundMixer::play(const int16_t* samples, int count, float gain) {
    if (count > 0 && voices_.size() < kMost) voices_.push_back({samples, count, 0, gain});
}

void SoundMixer::mix(int16_t* out, int frames) {
    constexpr int kTimes = kRate / kSoundRate;
    static_assert(kSoundRate * kTimes == kRate);
    for (int f = 0; f < frames; ++f) {
        float sum = 0;
        for (Voice& v : voices_) {
            const int i = v.at / kTimes, part = v.at % kTimes;
            if (i >= v.count) continue;
            const float a = v.samples[i], b = i + 1 < v.count ? v.samples[i + 1] : 0;
            sum += (a + (b - a) * float(part) / kTimes) * v.gain;
            ++v.at;
        }
        const int16_t both = int16_t(std::clamp(sum, -32768.0f, 32767.0f));
        *out++ = both, *out++ = both;
    }
    std::erase_if(voices_, [](const Voice& v) { return v.at / kTimes >= v.count; });
}

Sound SoundGate::pass(Sound s, uint64_t now) {
    if (s != Sound::Edge) return s;
    const bool held = edgeAt_ && now - edgeAt_ < 450;  // longer than the wait before a held direction repeats
    edgeAt_ = now;
    return held ? Sound::None : s;
}

}  // namespace ltnx
