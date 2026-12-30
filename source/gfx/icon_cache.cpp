// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "gfx/icon_cache.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>

#include "core/log.hpp"
#include "gfx/at_end.hpp"

namespace ltnx {
namespace {

bool readSource(const IconSource& src, std::vector<uint8_t>& out) {
    if (src.bytes) {
        out = *src.bytes;
        return !out.empty();
    }
    FILE* f = std::fopen(src.realPath.c_str(), "rb");
    if (!f) return false;
    uint64_t size = src.size;
    if (size == 0 && std::fseek(f, 0, SEEK_END) == 0) size = uint64_t(std::max(0L, std::ftell(f)));
    bool ok = size > 0 && size <= uint64_t(24) * 1024 * 1024 && std::fseek(f, long(src.offset), SEEK_SET) == 0 && memoryFor(size);
    if (ok) {
        out.resize(size);
        ok = std::fread(out.data(), 1, out.size(), f) == out.size();
    }
    std::fclose(f);
    return ok;
}

NVGcolor edgeColor(const Pixels& p) {
    unsigned long sum[3] = {0, 0, 0}, n = 0;
    auto add = [&](int x, int y) {
        const uint8_t* c = p.rgba.data() + (size_t(y) * size_t(p.w) + size_t(x)) * 4;
        for (int i = 0; i < 3; ++i) sum[i] += c[i];
        ++n;
    };
    for (int x = 0; x < p.w; ++x) add(x, 0), add(x, p.h - 1);
    for (int y = 0; y < p.h; ++y) add(0, y), add(p.w - 1, y);
    return nvgRGB(uint8_t(sum[0] / n), uint8_t(sum[1] / n), uint8_t(sum[2] / n));
}

// Blurred ones are kept small: the GPU makes them smooth again at full size.
Pixels shape(const Pixels& src, int w, int h, Fit fit) {
    switch (fit) {
        case Fit::Square: {
            const int side = std::min({w, src.w, src.h});  // never upscaled here
            return cropTo(src, side, side);
        }
        case Fit::Whole: return fitSquare(src, std::min(w, std::max(src.w, src.h)));
        case Fit::Crop: return cropTo(src, w, h);
        case Fit::Inside: return fitInto(src, w, h);
        case Fit::Logo: {
            Pixels p = fitInto(src, w, h);
            clearBackground(p);
            return p;
        }
        case Fit::Soft:
        case Fit::Strong: {
            const bool strong = fit == Fit::Strong;
            Pixels p = cropTo(src, strong ? 160 : 320, strong ? 90 : 180);
            blur(p, std::max(1, p.w * (strong ? 5 : 3) / (strong ? 160 : 320)));
            return p;
        }
    }
    return {};
}

bool fillsScreen(int w, Fit fit) { return fit == Fit::Soft || fit == Fit::Strong || w >= 1280; }

std::string idOf(const std::string& key, int w, int h, Fit fit) {
    if (fit == Fit::Soft || fit == Fit::Strong) w = h = 0;
    return key + "@" + std::to_string(w) + "x" + std::to_string(h) + "/" + std::to_string(int(fit));
}

}  // namespace

IconCache::IconCache(NVGcontext* vg, size_t budgetBytes, const std::function<void(int)>& threadSetup)
    : vg_(vg), budget_(budgetBytes) {
    for (int i = 0; i < 2; ++i)
        workers_[i] = std::thread([this, i, threadSetup] {
            if (threadSetup) threadSetup(i);
            work(i == 1);
        });
}

IconCache::~IconCache() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stop_ = true;
        jobs_.clear();
        later_.clear();
    }
    cv_.notify_all();
    for (std::thread& t : workers_)
        if (t.joinable()) t.join();
    for (auto& [id, e] : entries_)
        if (e.icon.image) nvgDeleteImage(vg_, e.icon.image);
}

Icon IconCache::get(const std::string& key, const IconSource& src, int px, Fit fit) { return get(key, src, px, px, fit); }

Icon IconCache::get(const std::string& key, const IconSource& src, int w, int h, Fit fit) {
    std::string id = idOf(key, w, h, fit);
    Entry& e = entries_[id];
    e.lastUsed = frame_;
    if (e.icon.image || e.icon.failed || (e.queued && !e.later)) return e.icon;
    const bool moves = e.later;  // it was only being prepared: now it is needed
    e.queued = true, e.later = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (moves) {
            const auto it = std::find_if(later_.begin(), later_.end(), [&](const Job& j) { return j.id == id; });
            if (it == later_.end()) return e.icon;  // a worker has it
            later_.erase(it);
            --inFlight_;
        }
        jobs_.push_back({id, src, w, h, fit});
        ++inFlight_;
    }
    cv_.notify_all();  // the woken one must not be the one that takes no such job
    return e.icon;
}

void IconCache::cancel(const std::string& key, int w, int h, Fit fit) {
    const std::string id = idOf(key, w, h, fit);
    const auto e = entries_.find(id);
    if (e == entries_.end() || !e->second.queued || e->second.later) return;
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = std::find_if(jobs_.begin(), jobs_.end(), [&](const Job& j) { return j.id == id; });
    if (it == jobs_.end()) return;
    jobs_.erase(it);
    --inFlight_;
    e->second.queued = false;
}

void IconCache::prepare(const std::vector<Want>& wants) {
    wanted_.clear();
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const Job& j : later_)
            if (const auto it = entries_.find(j.id); it != entries_.end()) it->second.queued = it->second.later = false;
        inFlight_ -= int(later_.size());
        later_.clear();
        for (const Want& w : wants) {
            std::string id = idOf(w.key, w.w, w.h, w.fit);
            Entry& e = entries_[id];
            e.lastUsed = frame_;
            if (!e.icon.image && !e.icon.failed && !e.queued) {
                e.queued = e.later = true;
                later_.push_back({id, w.src, w.w, w.h, w.fit});
                ++inFlight_;
            }
            wanted_.push_back(std::move(id));
        }
    }
    cv_.notify_all();
}

void IconCache::beginFrame() {
    ++frame_;
    for (const std::string& id : wanted_)
        if (const auto it = entries_.find(id); it != entries_.end()) it->second.lastUsed = frame_;
}

bool IconCache::pump() {
    std::vector<Done> done;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        done.swap(done_);
    }
    for (auto& d : done) {
        auto it = entries_.find(d.id);
        if (it == entries_.end()) continue;  // evicted meanwhile
        Entry& e = it->second;
        e.queued = e.later = false;
        if (d.pixels.empty()) {
            e.icon.failed = true;
            continue;
        }
        if (e.icon.image) {  // forgotten and asked again meanwhile: this is the newer one
            nvgDeleteImage(vg_, e.icon.image);
            bytes_ -= e.bytes;
        }
        e.icon.image = nvgCreateImageRGBA(vg_, d.pixels.w, d.pixels.h, kImageComesAndGoes, d.pixels.rgba.data());
        e.icon.failed = !e.icon.image;
        e.icon.w = d.pixels.w, e.icon.h = d.pixels.h;
        e.icon.edge = d.edge;
        e.bytes = d.pixels.rgba.size();
        bytes_ += e.bytes;
    }
    if (bytes_ > budget_) evict(budget_ * 3 / 4);
    return !done.empty();
}

void IconCache::retryFailed() {
    for (auto it = entries_.begin(); it != entries_.end();)
        if (it->second.icon.failed) it = entries_.erase(it);
        else ++it;
}

void IconCache::forget(const std::string& key) {
    for (auto it = entries_.begin(); it != entries_.end();) {
        if (!it->first.starts_with(key + "@")) {
            ++it;
            continue;
        }
        if (it->second.icon.image) {
            nvgDeleteImage(vg_, it->second.icon.image);
            bytes_ -= it->second.bytes;
        }
        it = entries_.erase(it);
    }
}

void IconCache::dropAll() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        inFlight_ -= int(jobs_.size() + later_.size());
        jobs_.clear();
        later_.clear();
    }
    // What a worker is busy with needs memory too.
    for (int i = 0; i < 200 && inFlight_ > 0; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    {
        std::lock_guard<std::mutex> lock(mutex_);
        std::vector<Done>().swap(done_);
    }
    for (auto& [id, e] : entries_)
        if (e.icon.image) nvgDeleteImage(vg_, e.icon.image);
    entries_.clear();
    wanted_.clear();
    bytes_ = 0;
}

bool IconCache::busy() { return inFlight_ > 0; }

void IconCache::evict(size_t until) {
    std::vector<std::pair<uint64_t, std::string>> loaded;
    for (auto& [id, e] : entries_)
        if (e.icon.image && e.lastUsed < frame_) loaded.emplace_back(e.lastUsed, id);  // not in the last frame
    std::sort(loaded.begin(), loaded.end());
    for (auto& [used, id] : loaded) {
        if (bytes_ <= until) break;
        Entry& e = entries_[id];
        nvgDeleteImage(vg_, e.icon.image);
        bytes_ -= e.bytes;
        entries_.erase(id);
    }
}

void IconCache::work(bool prepares) {
    const AtEnd atEnd;
    for (;;) {
        Job job;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            cv_.wait(lock, [&] { return stop_ || !jobs_.empty() || (prepares && !later_.empty()); });
            if (stop_) return;
            if (!jobs_.empty()) {
                // Newest first: what is on screen now matters more than what was.
                auto it = std::find_if(jobs_.rbegin(), jobs_.rend(), [](const Job& j) { return fillsScreen(j.w, j.fit); });
                if (it == jobs_.rend()) it = jobs_.rbegin();
                job = std::move(*it);
                jobs_.erase(std::next(it).base());
            } else {
                job = std::move(later_.front());
                later_.pop_front();
            }
        }
        const auto started = std::chrono::steady_clock::now();
        Done d {job.id, {}, {}};
        std::vector<uint8_t> file;
        if (readSource(job.src, file)) d.pixels = shape(decodePicture(file.data(), file.size()), job.w, job.h, job.fit);
        if (d.pixels.empty()) LOG("icon: could not load %s", job.id.c_str());
        else d.edge = edgeColor(d.pixels);
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count();
        if (ms > 250) LOG("icon: %d ms for %s", int(ms), job.id.c_str());
        {
            std::lock_guard<std::mutex> lock(mutex_);
            done_.push_back(std::move(d));
        }
        std::vector<uint8_t>().swap(file);  // dropAll() waits until this holds nothing
        --inFlight_;
    }
}

}  // namespace ltnx
