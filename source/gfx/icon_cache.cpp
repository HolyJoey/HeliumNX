// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "gfx/icon_cache.hpp"

#include <algorithm>
#include <cstdio>

#include "core/log.hpp"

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
    bool ok = size > 0 && size <= 24 * 1024 * 1024 && std::fseek(f, long(src.offset), SEEK_SET) == 0;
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

}  // namespace

IconCache::IconCache(NVGcontext* vg, size_t budgetBytes, std::function<void()> threadSetup)
    : vg_(vg), budget_(budgetBytes) {
    worker_ = std::thread([this, setup = std::move(threadSetup)] {
        if (setup) setup();
        work();
    });
}

IconCache::~IconCache() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stop_ = true;
        jobs_.clear();
    }
    cv_.notify_all();
    if (worker_.joinable()) worker_.join();
    for (auto& [id, e] : entries_)
        if (e.icon.image) nvgDeleteImage(vg_, e.icon.image);
}

Icon IconCache::get(const std::string& key, const IconSource& src, int px, Fit fit) { return get(key, src, px, px, fit); }

Icon IconCache::get(const std::string& key, const IconSource& src, int w, int h, Fit fit) {
    if (fit == Fit::Soft || fit == Fit::Strong) w = h = 0;
    std::string id = key + "@" + std::to_string(w) + "x" + std::to_string(h) + "/" + std::to_string(int(fit));
    Entry& e = entries_[id];
    e.lastUsed = frame_;
    if (e.icon.image || e.icon.failed || e.queued) return e.icon;
    e.queued = true;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        jobs_.push_back({id, src, w, h, fit});
        ++inFlight_;
    }
    cv_.notify_one();
    return e.icon;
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
        e.queued = false;
        if (d.pixels.empty()) {
            e.icon.failed = true;
            continue;
        }
        if (e.icon.image) {  // forgotten and asked again meanwhile: this is the newer one
            nvgDeleteImage(vg_, e.icon.image);
            bytes_ -= e.bytes;
        }
        e.icon.image = nvgCreateImageRGBA(vg_, d.pixels.w, d.pixels.h, 0, d.pixels.rgba.data());
        e.icon.failed = !e.icon.image;
        e.icon.w = d.pixels.w, e.icon.h = d.pixels.h;
        e.icon.edge = d.edge;
        e.bytes = d.pixels.rgba.size();
        bytes_ += e.bytes;
    }
    if (bytes_ > budget_) evict();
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

bool IconCache::busy() { return inFlight_ > 0; }

void IconCache::evict() {
    std::vector<std::pair<uint64_t, std::string>> loaded;
    for (auto& [id, e] : entries_)
        if (e.icon.image && e.lastUsed < frame_) loaded.emplace_back(e.lastUsed, id);  // not in the last frame
    std::sort(loaded.begin(), loaded.end());
    for (auto& [used, id] : loaded) {
        if (bytes_ <= budget_ * 3 / 4) break;
        Entry& e = entries_[id];
        nvgDeleteImage(vg_, e.icon.image);
        bytes_ -= e.bytes;
        entries_.erase(id);
    }
}

void IconCache::work() {
    for (;;) {
        Job job;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            cv_.wait(lock, [this] { return stop_ || !jobs_.empty(); });
            if (stop_) return;
            // Newest first: what is on screen now matters more than what was.
            job = std::move(jobs_.back());
            jobs_.pop_back();
        }
        Done d {job.id, {}, {}};
        std::vector<uint8_t> file;
        if (readSource(job.src, file)) d.pixels = shape(decodePicture(file.data(), file.size()), job.w, job.h, job.fit);
        if (d.pixels.empty()) LOG("icon: could not load %s", job.id.c_str());
        else d.edge = edgeColor(d.pixels);
        {
            std::lock_guard<std::mutex> lock(mutex_);
            done_.push_back(std::move(d));
        }
        --inFlight_;
    }
}

}  // namespace ltnx
