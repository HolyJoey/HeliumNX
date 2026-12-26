// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "platform/nx/sound_nx.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <malloc.h>

#include "core/log.hpp"

namespace ltnx {

void SoundPlayer::open(const std::string& path) {
    if (opened_) return;
    opened_ = true;
    loader_ = std::thread([this, path] {
        svcSetThreadCoreMask(CUR_THREAD_HANDLE, 2, 1u << 2);
        svcSetThreadPriority(CUR_THREAD_HANDLE, 0x2D);  // one step below the main thread
        load(path);
    });
}

void SoundPlayer::load(const std::string& path) {
    const u64 from = armTicksToNs(armGetSystemTick());
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) {
        LOG("sound: %s is not there", path.c_str());
        return;
    }
    std::fseek(f, 0, SEEK_END);
    const long all = std::ftell(f);
    if (all > kWavHeader) {
        bytes_ = size_t(all - kWavHeader);
        pool_ = memalign(AUDREN_MEMPOOL_ALIGNMENT, (bytes_ + AUDREN_MEMPOOL_ALIGNMENT - 1) & ~size_t(AUDREN_MEMPOOL_ALIGNMENT - 1));
    }
    const bool read = pool_ && std::fseek(f, kWavHeader, SEEK_SET) == 0 && std::fread(pool_, 1, bytes_, f) == bytes_;
    std::fclose(f);
    const SoundClip last = soundClip(Sound::Start);
    if (!read || size_t(last.from + last.count) * sizeof(s16) > bytes_) {
        LOG("sound: could not read %s", path.c_str());
        return;
    }
    const size_t poolSize = (bytes_ + AUDREN_MEMPOOL_ALIGNMENT - 1) & ~size_t(AUDREN_MEMPOOL_ALIGNMENT - 1);
    armDCacheFlush(pool_, poolSize);

    AudioRendererConfig config {};
    config.output_rate = AudioRendererOutputRate_48kHz;
    config.num_voices = kVoices;
    config.num_sinks = 1;
    config.num_mix_objs = 1;
    config.num_mix_buffers = 2;
    Result rc = audrenInitialize(&config);
    audren_ = R_SUCCEEDED(rc);
    if (audren_) {
        rc = audrvCreate(&drv_, &config, 2);
        driver_ = R_SUCCEEDED(rc);
    }
    if (!driver_) {
        LOG("sound: no audio: 0x%x", rc);
        return;
    }
    const int pool = audrvMemPoolAdd(&drv_, pool_, poolSize);
    static constexpr std::array<u8, 2> kSides {0, 1};
    if (!audrvMemPoolAttach(&drv_, pool) || audrvDeviceSinkAdd(&drv_, AUDREN_DEFAULT_DEVICE_NAME, 2, kSides.data()) < 0) {
        LOG("sound: the audio could not be set up");
        return;
    }
    for (int i = 0; i < kVoices; ++i) {
        if (!audrvVoiceInit(&drv_, i, 1, PcmFormat_Int16, kSoundRate)) {
            LOG("sound: no voice %d", i);
            return;
        }
        audrvVoiceSetDestinationMix(&drv_, i, AUDREN_FINAL_MIX_ID);
        audrvVoiceSetMixFactor(&drv_, i, 1, 0, 0);
        audrvVoiceSetMixFactor(&drv_, i, 1, 0, 1);
    }
    rc = audrvUpdate(&drv_);
    if (R_FAILED(rc)) {
        LOG("sound: first update: 0x%x", rc);
        return;
    }
    LOG("sound: ready after %llu ms, %zu KB", static_cast<unsigned long long>((armTicksToNs(armGetSystemTick()) - from) / 1000000), bytes_ >> 10);
    ready_ = true;
}

void SoundPlayer::play(Sound s, float gain, u64 now) {
    const SoundClip clip = soundClip(s);
    if (!ready_ || clip.count <= 0) return;
    if (!running_) {
        if (const Result rc = audrenStartAudioRenderer(); R_FAILED(rc)) {
            LOG("sound: start: 0x%x", rc);
            ready_ = false;  // it would fail each time
            return;
        }
        running_ = true;
    }
    audrvUpdate(&drv_);  // which ones are done?
    const auto it = std::find_if(bufs_.begin(), bufs_.end(), [](const AudioDriverWaveBuf& b) { return b.state == AudioDriverWaveBufState_Free || b.state == AudioDriverWaveBufState_Done; });
    if (it == bufs_.end()) return;  // enough to hear already
    const int voice = int(it - bufs_.begin());
    *it = {};
    it->data_raw = pool_;
    it->size = bytes_;
    it->start_sample_offset = clip.from;
    it->end_sample_offset = clip.from + clip.count;
    audrvVoiceSetVolume(&drv_, voice, gain);
    if (!audrvVoiceAddWaveBuf(&drv_, voice, &*it)) return;
    audrvVoiceStart(&drv_, voice);
    audrvUpdate(&drv_);
    until_ = std::max(until_, now + u64(clip.count) * 1000 / kSoundRate);
}

void SoundPlayer::tick(u64 now) {
    if (!running_ || now < until_ + 1500) return;
    audrvUpdate(&drv_);
    audrenStopAudioRenderer();
    running_ = false;
}

void SoundPlayer::close() {
    if (loader_.joinable()) loader_.join();
    ready_ = false;
    if (running_) audrenStopAudioRenderer();
    running_ = false;
    if (driver_) audrvClose(&drv_);
    if (audren_) audrenExit();
    driver_ = audren_ = opened_ = false;
    std::free(pool_);
    pool_ = nullptr;
    bufs_ = {};
}

}  // namespace ltnx
