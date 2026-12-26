// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/sounds.hpp"

#include <array>

#include "platform/platform.hpp"

namespace ltnx {
namespace {

constexpr size_t kCount = size_t(Sound::None);
constexpr std::array<SoundClip, kCount> kClips {{
    {0, 3204},  // move
    {3684, 3543},  // edge
    {7706, 5191},  // tab
    {13378, 7176},  // open
    {21034, 5929},  // back
    {27443, 5237},  // on
    {33160, 5322},  // off
    {38961, 18656},  // unlock
    {58098, 16241},  // notice
    {74819, 9865},  // error
    {85164, 31477},  // start
}};
constexpr std::array<const char*, kCount> kNames {"move", "edge", "tab", "open", "back", "on", "off", "unlock", "notice", "error", "start"};
constexpr uint32_t kWays = BtnUp | BtnDown | BtnLeft | BtnRight;

}  // namespace

SoundClip soundClip(Sound s) { return s < Sound::None ? kClips[size_t(s)] : SoundClip {}; }
const char* soundName(Sound s) { return s < Sound::None ? kNames[size_t(s)] : "none"; }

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

Sound SoundGate::pass(Sound s, uint64_t now) {
    if (s != Sound::Edge) return s;
    const bool held = edgeAt_ && now - edgeAt_ < 450;  // longer than the wait before a held direction repeats
    edgeAt_ = now;
    return held ? Sound::None : s;
}

}  // namespace ltnx
