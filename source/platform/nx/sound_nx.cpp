// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "platform/nx/sound_nx.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <malloc.h>

#include "core/log.hpp"

namespace ltnx {

void SoundOut::want(bool on) {
    if (failed_) return;
    if (on) begin();
    {
        std::scoped_lock l(lock_);
        wanted_ = on;
    }
    changed_.notify_one();
}

void SoundOut::setFront(bool on) {
    {
        std::scoped_lock l(lock_);
        if (front_ == on) return;
        front_ = on;
    }
    changed_.notify_one();
}

void SoundOut::begin() {
    if (!thread_.joinable()) thread_ = std::thread([this] { run(); });
}

void SoundOut::setMusic(std::vector<Song> songs, bool shuffle) {
    music_.setup([] {
        svcSetThreadCoreMask(CUR_THREAD_HANDLE, 2, 1u << 2);
        svcSetThreadPriority(CUR_THREAD_HANDLE, 0x2C);  // before the pictures: a song must not wait for them
    });
    const bool before = music_.audible();
    music_.set(std::move(songs), shuffle);
    if (!before) wakeUp();  // it was on without a song, and now there is one
}

void SoundOut::wakeUp() {
    if (failed_ || !music_.audible()) return;
    begin();
    { const std::scoped_lock l(lock_); }  // it is waiting, or it sees this
    changed_.notify_one();
}

void SoundOut::playMusic(bool on, float gain) {
    if (failed_) return;
    const bool before = music_.audible();
    music_.play(on, gain);
    if (!before) wakeUp();
}

bool SoundOut::play(const s16* samples, int count, float gain) {
    if (failed_) return false;
    begin();
    {
        std::scoped_lock l(lock_);
        mixer_.play(samples, count, gain);
    }
    changed_.notify_one();
    return true;
}

void SoundOut::close() {
    {
        std::scoped_lock l(lock_);
        quit_ = true;
    }
    changed_.notify_one();
    if (thread_.joinable()) thread_.join();
    music_.close();
}

void SoundOut::run() {
    svcSetThreadCoreMask(CUR_THREAD_HANDLE, 2, 1u << 2);
    svcSetThreadPriority(CUR_THREAD_HANDLE, 0x2B);  // a late piece is a click
    constexpr size_t kPieces = 4, kRoom = 0x1000;
    constexpr int kFrames = 512;  // 11 ms
    static_assert(kFrames * 2 * sizeof(s16) <= kRoom);
    u8* const room = static_cast<u8*>(memalign(0x1000, kPieces * kRoom));
    if (!room) {
        LOG("sound: no memory to play");
        failed_ = true;
        return;
    }
    Result rc = 0;
    std::array<AudioOutBuffer, kPieces> pieces {};
    std::array<bool, kPieces> out {};  // with the system
    bool open = false, on = false;
    std::unique_lock l(lock_);
    for (;;) {
        bool any = std::any_of(out.begin(), out.end(), [](bool b) { return b; });
        if (!any) changed_.wait(l, [&] { return quit_ || busy() || wanted_ != on || (open && !front_); });
        if (quit_) break;
        if (!any && !front_ && !busy()) {  // what still sounds is heard first: the start of a game
            if (on) audoutStopAudioOut();
            if (open) audoutExit();
            open = on = false;
            changed_.wait(l, [&] { return quit_ || busy() || front_; });
            continue;
        }
        if (!open) {
            l.unlock();  // the main thread must not wait for this
            rc = audoutInitialize();
            l.lock();
            if (R_FAILED(rc)) {
                LOG("sound: no second way to play: 0x%x", rc);
                failed_ = true;
                break;
            }
            open = true;
            continue;
        }
        if (!on) {
            if (rc = audoutStartAudioOut(); R_FAILED(rc)) {
                LOG("sound: second way to play: 0x%x", rc);
                failed_ = true;
                break;
            }
            on = true;
        } else if (!any && !wanted_ && !busy()) {
            audoutStopAudioOut();
            on = false;
            continue;
        }
        for (size_t i = 0; i < kPieces && busy(); ++i) {
            if (out[i]) continue;
            s16* const pcm = reinterpret_cast<s16*>(room + i * kRoom);
            mixer_.mix(pcm, kFrames);
            music_.add(pcm, kFrames);
            armDCacheFlush(pcm, kRoom);
            pieces[i] = {};
            pieces[i].buffer = pcm;
            pieces[i].buffer_size = kRoom;
            pieces[i].data_size = kFrames * 2 * sizeof(s16);
            if (rc = audoutAppendAudioOutBuffer(&pieces[i]); R_FAILED(rc)) {
                LOG("sound: piece: 0x%x", rc);
                failed_ = true;
                break;
            }
            out[i] = any = true;
        }
        if (failed_) break;
        if (!any) continue;
        l.unlock();
        AudioOutBuffer* done = nullptr;
        u32 count = 0;
        audoutWaitPlayFinish(&done, &count, 50'000'000);
        while (count && done) {
            for (size_t i = 0; i < kPieces; ++i)
                if (done == &pieces[i]) out[i] = false;
            done = nullptr;
            if (R_FAILED(audoutGetReleasedAudioOutBuffer(&done, &count))) break;
        }
        l.lock();
    }
    l.unlock();
    if (on) audoutStopAudioOut();
    if (open) audoutExit();
    std::free(room);
}

void SoundPlayer::open(const std::string& path, bool homeMenu) {
    if (opened_) return;
    opened_ = true;
    homeMenu_ = homeMenu;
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
    const SoundClip last = soundClip(Sound::Start, int(soundStyles().size()) - 1);
    if (!read || size_t(last.from + last.count) * sizeof(s16) > bytes_) {
        LOG("sound: could not read %s", path.c_str());
        return;
    }
    const size_t poolSize = (bytes_ + AUDREN_MEMPOOL_ALIGNMENT - 1) & ~size_t(AUDREN_MEMPOOL_ALIGNMENT - 1);
    armDCacheFlush(pool_, poolSize);
    if (homeMenu_) {
        LOG("sound: ready after %llu ms, %zu KB, without the audio renderer", static_cast<unsigned long long>((armTicksToNs(armGetSystemTick()) - from) / 1000000), bytes_ >> 10);
        ready_ = true;
        return;
    }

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

void SoundPlayer::play(SoundClip clip, float gain, u64 now) {
    if (!ready_ || clip.count <= 0) return;
    if (homeMenu_ || watched_) {
        const bool played = out_.play(static_cast<const s16*>(pool_) + clip.from, clip.count, gain);
        if (played || homeMenu_) return;
    }
    if (stopping_) return;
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

void SoundPlayer::tick(u64 now, bool watched, bool front) {
    if (watched != watched_ && ready_) {
        watched_ = watched;
        out_.want(watched);
        LOG("sound: %s", watched ? "so that Frame Tap hears it" : "as usual again");
    }
    if (!front) out_.cutMusic();
    out_.setFront(front);
    // Behind a game at once: audio that stays on, even when it is quiet, seems to make the game load slower.
    if (running_ && now >= until_ + (front ? 1500 : 150)) stopSoon(front);
}

// The system waits, without an end, until the audio really stopped. On a thread of its own: should that ever take
// long, HeliumNX still hears the HOME button, and is only quiet until then.
void SoundPlayer::stopSoon(bool front) {
    if (stopper_.joinable()) stopper_.join();  // it is done: nothing runs before that
    audrvUpdate(&drv_);
    running_ = false;
    stopping_ = true;
    stopper_ = std::thread([this, front] {
        svcSetThreadCoreMask(CUR_THREAD_HANDLE, 2, 1u << 2);
        const u64 from = armTicksToNs(armGetSystemTick());
        const Result rc = audrenStopAudioRenderer();
        const u64 ms = (armTicksToNs(armGetSystemTick()) - from) / 1000000;
        // Not each time: a game may be starting, and then nothing goes to the SD card (lookAtApp()).
        if (R_FAILED(rc) || ms > 200) LOG("sound: off%s after %llu ms: 0x%x", front ? "" : " behind the game", static_cast<unsigned long long>(ms), rc);
        stopping_ = false;
    });
}

void SoundPlayer::rest() {
    out_.cutMusic();
    if (stopper_.joinable()) stopper_.join();
    if (!running_) return;
    audrvUpdate(&drv_);
    audrenStopAudioRenderer();
    running_ = false;
}

void SoundPlayer::close() {
    if (loader_.joinable()) loader_.join();
    ready_ = watched_ = false;
    out_.close();  // before the samples go
    rest();
    if (driver_) audrvClose(&drv_);
    if (audren_) audrenExit();
    driver_ = audren_ = opened_ = false;
    std::free(pool_);
    pool_ = nullptr;
    bufs_ = {};
}

}  // namespace ltnx
