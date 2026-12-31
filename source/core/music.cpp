// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/music.hpp"

#include <dirent.h>
#include <strings.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <utility>

#include "core/log.hpp"

#define MINIMP3_IMPLEMENTATION
#define MINIMP3_ONLY_MP3
#include <minimp3.h>

namespace ltnx {
namespace {

constexpr size_t kInput = 16384;           // the longest frame, and enough after it to be sure that it is one
constexpr size_t kNoMusic = 512 * size_t(1024);  // so far without a frame: not an MP3
constexpr size_t kMostSongs = 500;
constexpr int kTwice = 2;                  // our own songs are short: each plays twice before the next
constexpr int kFade = 2 * Mp3Reader::kRate;  // at the end of those
constexpr float kMusicStep = 1.0f / (0.3f * float(Mp3Reader::kRate));  // from silent to full in 0.3 s

// Between the two in the middle.
float between(const std::array<float, 4>& s, float t) {
    const float a = (3 * (s[1] - s[2]) + s[3] - s[0]) / 2, b = s[0] - 2.5f * s[1] + 2 * s[2] - s[3] / 2, c = (s[2] - s[0]) / 2;
    return ((a * t + b) * t + c) * t + s[1];
}

int16_t loudest(float v) { return int16_t(std::clamp(v, -32768.0f, 32767.0f)); }

}  // namespace

std::vector<Song> ownSongs(const std::string& folder) {
    // From half a second on, so many beats.
    const auto song = [&](const char* name, const char* file, double beats, double perMinute) { return Song {name, folder + "/" + file, 0.5, 0.5 + beats * 60 / perMinute}; };
    return {song("Float", "float.mp3", 128, 76), song("8-bit", "8-bit.mp3", 128, 100), song("Night Drive", "night-drive.mp3", 256, 174)};
}

bool isSongFile(const std::string& name) { return name.size() > 4 && name[0] != '.' && strcasecmp(name.c_str() + name.size() - 4, ".mp3") == 0; }

std::vector<Song> songsIn(const std::string& folder) {
    std::vector<Song> out;
    DIR* const d = opendir(folder.c_str());
    if (!d) return out;
    while (const dirent* e = readdir(d)) {
        const std::string name = e->d_name;
        if (isSongFile(name) && e->d_type != DT_DIR && out.size() < kMostSongs) out.push_back({name.substr(0, name.size() - 4), folder + "/" + name});
    }
    closedir(d);
    std::sort(out.begin(), out.end(), [](const Song& a, const Song& b) {
        const int c = strcasecmp(a.name.c_str(), b.name.c_str());
        return c ? c < 0 : a.name < b.name;
    });
    return out;
}

std::vector<Song> pickSongs(const std::vector<Song>& ours, const std::vector<Song>& mine, int mode, const std::string& one) {
    if (mode == kMusicOurs) return ours;
    if (mode == kMusicMine) return mine;
    if (mode != kMusicAll && mode != kMusicOne) return {};
    std::vector<Song> all = ours;
    all.insert(all.end(), mine.begin(), mine.end());
    if (mode == kMusicAll || all.empty()) return all;
    const auto it = std::find_if(all.begin(), all.end(), [&](const Song& s) { return s.name == one; });
    return {it != all.end() ? *it : all.front()};
}

struct Mp3Reader::Decoder {
    mp3dec_t d {};
    std::array<mp3d_sample_t, MINIMP3_MAX_SAMPLES_PER_FRAME> pcm {};
};

Mp3Reader::Mp3Reader() = default;
Mp3Reader::~Mp3Reader() { close(); }

void Mp3Reader::rest() {
    if (file_) std::fclose(file_);
    file_ = nullptr;
}

void Mp3Reader::close() {
    rest();
    path_.clear(), in_.clear(), pcm_.clear();
    used_ = 0, at_ = 0;
}

bool Mp3Reader::open(const std::string& path) {
    close();
    file_ = std::fopen(path.c_str(), "rb");
    if (!file_) return false;
    // Names and a picture of the album may come first.
    std::array<uint8_t, 10> tag {};
    if (std::fread(tag.data(), 1, tag.size(), file_) == tag.size() && tag[0] == 'I' && tag[1] == 'D' && tag[2] == '3')
        at_ = 10 + ((tag[6] & 0x7F) << 21 | (tag[7] & 0x7F) << 14 | (tag[8] & 0x7F) << 7 | (tag[9] & 0x7F)) + (tag[5] & 0x10 ? 10 : 0);
    if (std::fseek(file_, at_, SEEK_SET) != 0) return false;
    path_ = path;
    if (!dec_) dec_ = std::make_unique<Decoder>();
    mp3dec_init(&dec_->d);
    pos_ = 0, rate_ = 0;
    last_ = {};
    return frame();
}

// More of the file into in_. False: there is no more.
bool Mp3Reader::fill() {
    if (!file_) {
        file_ = std::fopen(path_.c_str(), "rb");
        if (!file_ || std::fseek(file_, at_, SEEK_SET) != 0) return false;
    }
    in_.erase(in_.begin(), in_.begin() + std::ptrdiff_t(used_));
    used_ = 0;
    const size_t have = in_.size();
    in_.resize(kInput * 2);
    const size_t n = std::fread(in_.data() + have, 1, in_.size() - have, file_);
    in_.resize(have + n);
    at_ += long(n);
    return n > 0;
}

// The next frame into pcm_. False at the end.
bool Mp3Reader::frame() {
    size_t skipped = 0;
    for (;;) {
        if (in_.size() - used_ < kInput && !fill() && used_ >= in_.size()) return false;
        mp3dec_frame_info_t info {};
        const int n = mp3dec_decode_frame(&dec_->d, in_.data() + used_, int(in_.size() - used_), dec_->pcm.data(), &info);
        if (!info.frame_bytes) return false;
        used_ += size_t(info.frame_bytes);
        if (n <= 0 || info.hz <= 0) {
            skipped += size_t(info.frame_bytes);
            if (skipped > kNoMusic) return false;
            continue;
        }
        rate_ = info.hz;
        step_ = double(rate_) / kRate;
        pcm_.resize(size_t(n) * 2);
        const bool mono = info.channels == 1;
        for (size_t i = 0; i < size_t(n); ++i) {
            pcm_[2 * i] = dec_->pcm[mono ? i : 2 * i];
            pcm_[2 * i + 1] = dec_->pcm[mono ? i : 2 * i + 1];
        }
        return true;
    }
}

bool Mp3Reader::read(std::vector<int16_t>& out) {
    out.clear();
    if (path_.empty()) return false;
    if (pcm_.empty() && !frame()) return false;
    for (size_t i = 0; i < pcm_.size(); i += 2) {
        for (size_t side = 0; side < 2; ++side) {
            auto& s = last_[side];
            s = {s[1], s[2], s[3], float(pcm_[i + side])};
        }
        for (; pos_ < 1; pos_ += step_)
            for (const auto& s : last_) out.push_back(loudest(between(s, float(pos_))));
        pos_ -= 1;
    }
    pcm_.clear();
    return true;
}

bool isMusic(const std::string& path) {
    Mp3Reader r;
    return r.open(path);
}

void MusicPlayer::set(std::vector<Song> songs, bool shuffle) {
    {
        const std::scoped_lock l(lock_);
        if (songs == songs_ && shuffle == shuffle_) return;
        songs_ = std::move(songs), shuffle_ = shuffle, fresh_ = true;
        nothing_ = songs_.empty();
        if (!songs_.empty() && !thread_.joinable())
            thread_ = std::thread([this] {
                if (setup_) setup_();
                work();
            });
    }
    wake_.notify_one();
}

void MusicPlayer::play(bool on, float gain) {
    gain_ = gain;
    if (playing_.exchange(on) != on) {
        {
            const std::scoped_lock l(lock_);
            if (on) fresh_ = true, nothing_ = songs_.empty();  // also tries again what could not be read
        }
        wake_.notify_one();
    }
}

void MusicPlayer::skip() {
    {
        const std::scoped_lock l(lock_);
        skip_ = true;
    }
    wake_.notify_one();
}

void MusicPlayer::cut() {
    if (!audible()) return;
    playing_ = false;
    const std::scoped_lock l(ringLock_);
    level_ = 0;
    heard_ = false;
}

void MusicPlayer::close() {
    {
        const std::scoped_lock l(lock_);
        quit_ = true;
    }
    wake_.notify_one();
    if (thread_.joinable()) thread_.join();
    playing_ = heard_ = false;
}

std::string MusicPlayer::current() const {
    const std::scoped_lock l(lock_);
    return now_;
}

void MusicPlayer::add(int16_t* out, int frames) {
    const std::scoped_lock l(ringLock_);
    const float goal = playing_ ? gain_.load() : 0;
    for (int f = 0; f < frames; ++f, out += 2) {
        if (!count_) break;  // nothing read yet: it goes on when there is
        level_ = level_ < goal ? std::min(goal, level_ + kMusicStep) : std::max(goal, level_ - kMusicStep);
        if (level_ <= 0 && !playing_) break;
        for (size_t side = 0; side < 2; ++side) out[side] = loudest(float(out[side]) + float(ring_[2 * head_ + side]) * level_);
        head_ = (head_ + 1) % kRing;
        --count_;
    }
    if (!count_) level_ = 0;  // comes back softly
    heard_ = level_ > 0;
    if (count_ <= kRing / 2 && !low_.exchange(true)) wake_.notify_one();
}

// The next song that can be played. first: of a new list.
void MusicPlayer::next(bool first) {
    const std::string before = song_.path;
    for (size_t tries = 0; tries < list_.size(); ++tries) {
        if (first || ++turn_ >= order_.size()) {
            turn_ = 0;
            order_.resize(list_.size());
            for (size_t i = 0; i < order_.size(); ++i) order_[i] = i;
            if (mixed_) {
                const auto dice = [this](size_t n) { return seed_ = seed_ * 1664525 + 1013904223, size_t(seed_ >> 8) % n; };
                for (size_t i = order_.size(); i > 1; --i) std::swap(order_[i - 1], order_[dice(i)]);
                if (order_.size() > 1 && list_[order_[0]].path == before) std::swap(order_[0], order_.back());  // not the same one again
            }
            first = false;
        }
        song_ = list_[order_[turn_]];
        done_ = 0, rounds_ = 0;
        open_ = reader_.open(song_.path);
        if (open_) {
            LOG("music: song %zu of %zu", order_[turn_] + 1, list_.size());
            const std::scoped_lock l(lock_);
            now_ = song_.name;
            return;
        }
        LOG("music: song %zu cannot be played", order_[turn_] + 1);
    }
    open_ = false;
    reader_.close();
    list_.clear();  // none of them: quiet for now
    nothing_ = true;
}

// The next piece of what is to be heard. False: another song has to be opened first.
bool MusicPlayer::more(std::vector<int16_t>& piece) {
    if (!reader_.read(piece)) {
        if (list_.size() == 1 && done_ && reader_.open(song_.path)) return done_ = 0, piece.clear(), true;
        return false;
    }
    const uint64_t start = done_, n = piece.size() / 2;
    done_ += n;
    if (song_.to <= 0) return true;
    // One of ours: only the part between from and to, round and round.
    const uint64_t from = uint64_t(std::llround(song_.from * Mp3Reader::kRate)), to = uint64_t(std::llround(song_.to * Mp3Reader::kRate));
    const bool last = list_.size() > 1 && rounds_ + 1 >= kTwice;
    if (last)
        for (uint64_t i = 0; i < n; ++i)
            if (const uint64_t at = start + i; at + kFade > to)
                for (size_t side = 0; side < 2; ++side) piece[size_t(2 * i) + side] = at >= to ? int16_t(0) : int16_t(float(piece[size_t(2 * i) + side]) * float(to - at) / float(kFade));
    const uint64_t a = std::clamp(from, start, start + n) - start, b = std::clamp(to, start, start + n) - start;
    piece.resize(size_t(2 * b));
    piece.erase(piece.begin(), piece.begin() + std::ptrdiff_t(2 * std::min(a, b)));
    if (done_ < to) return true;
    if (last) return done_ = 0, reader_.close(), true;  // its last piece; the next read() says that it is over
    ++rounds_;
    done_ = 0;
    return reader_.open(song_.path) || !piece.empty();
}

// Of the song that is open: also what was read ahead.
void MusicPlayer::forget() {
    open_ = false;
    reader_.close();
    const std::scoped_lock r(ringLock_);
    head_ = count_ = 0;
    low_ = true;
}

void MusicPlayer::work() {
    seed_ = uint32_t(std::chrono::steady_clock::now().time_since_epoch().count());
    ring_.resize(2 * kRing);
    std::vector<int16_t> piece;
    std::unique_lock l(lock_);
    while (!quit_) {
        if (std::exchange(fresh_, false)) {
            list_ = songs_, mixed_ = shuffle_;
            l.unlock();
            const auto same = std::find(list_.begin(), list_.end(), song_);
            if (open_ && same != list_.end()) {  // it goes on, and the rest comes after it
                order_.resize(list_.size());
                for (size_t i = 0; i < order_.size(); ++i) order_[i] = i;
                turn_ = mixed_ ? order_.size() : size_t(same - list_.begin());
            } else {
                order_.clear();
                forget();
            }
            l.lock();
            continue;
        }
        if (skip_ && playing_ && !list_.empty()) {
            skip_ = false;
            l.unlock();
            forget();
            l.lock();
            continue;
        }
        if (!playing_ || list_.empty()) {
            l.unlock();
            reader_.rest();  // no file stays open behind a game or asleep
            l.lock();
            if (!playing_ || list_.empty()) wake_.wait(l, [&] { return quit_ || fresh_ || (playing_ && !list_.empty()); });
            continue;
        }
        if (low_) {
            l.unlock();
            size_t room = kRing;
            {
                const std::scoped_lock r(ringLock_);
                room -= count_;
            }
            while (room > 8192) {  // a frame at 8 kHz is 6912 of ours
                if (!open_) next(order_.size() != list_.size());
                if (!open_) break;
                if (!more(piece)) {
                    open_ = false;
                    continue;
                }
                const std::scoped_lock r(ringLock_);
                for (size_t i = 0; i < piece.size(); i += 2) {
                    const size_t at = (head_ + count_) % kRing;
                    ring_[2 * at] = piece[i], ring_[2 * at + 1] = piece[i + 1];
                    ++count_;
                }
                room = kRing - count_;
                if (!playing_) break;
            }
            if (room < kRing / 2) low_ = false;
            l.lock();
        } else {
            wake_.wait_for(l, std::chrono::milliseconds(500), [&] { return quit_ || fresh_ || skip_ || !playing_ || low_; });
        }
    }
    l.unlock();
    reader_.close();
}

}  // namespace ltnx
