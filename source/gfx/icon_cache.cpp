#include "gfx/icon_cache.hpp"

#include <stb_image.h>  // implementation is in nanovg.c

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
    bool ok = size > 0 && size <= 8 * 1024 * 1024 && std::fseek(f, long(src.offset), SEEK_SET) == 0;
    if (ok) {
        out.resize(size);
        ok = std::fread(out.data(), 1, out.size(), f) == out.size();
    }
    std::fclose(f);
    return ok;
}

// Box filter from the middle square of (w x h) to (px x px).
std::vector<uint8_t> resize(const uint8_t* pixels, int fullW, int fullH, int px) {
    const int side = std::min(fullW, fullH);
    const uint8_t* src = pixels + (size_t((fullH - side) / 2) * size_t(fullW) + size_t((fullW - side) / 2)) * 4;
    const size_t stride = size_t(fullW);
    std::vector<uint8_t> out(size_t(px) * size_t(px) * 4);
    for (int y = 0; y < px; ++y) {
        int y0 = y * side / px, y1 = std::max(y0 + 1, (y + 1) * side / px);
        for (int x = 0; x < px; ++x) {
            int x0 = x * side / px, x1 = std::max(x0 + 1, (x + 1) * side / px);
            unsigned sum[4] = {0, 0, 0, 0}, n = 0;
            for (int sy = y0; sy < y1; ++sy)
                for (int sx = x0; sx < x1; ++sx) {
                    const uint8_t* p = src + (size_t(sy) * stride + size_t(sx)) * 4;
                    for (int c = 0; c < 4; ++c) sum[c] += p[c];
                    ++n;
                }
            uint8_t* d = &out[(size_t(y) * size_t(px) + size_t(x)) * 4];
            for (int c = 0; c < 4; ++c) d[c] = uint8_t(sum[c] / n);
        }
    }
    return out;
}

// The whole picture in the middle of a clear square, for logos.
std::vector<uint8_t> fitWhole(const uint8_t* pixels, int w, int h, int px) {
    const int side = std::max(w, h), dw = std::max(1, int(int64_t(w) * px / side)), dh = std::max(1, int(int64_t(h) * px / side));
    std::vector<uint8_t> out(size_t(px) * size_t(px) * 4);
    for (int y = 0; y < dh; ++y)
        for (int x = 0; x < dw; ++x) {
            const int y0 = y * h / dh, y1 = std::max(y0 + 1, (y + 1) * h / dh), x0 = x * w / dw, x1 = std::max(x0 + 1, (x + 1) * w / dw);
            unsigned long sum[3] = {0, 0, 0}, alpha = 0, n = 0;
            for (int sy = y0; sy < y1; ++sy)
                for (int sx = x0; sx < x1; ++sx, ++n) {
                    const uint8_t* p = pixels + (size_t(sy) * size_t(w) + size_t(sx)) * 4;
                    for (int c = 0; c < 3; ++c) sum[c] += static_cast<unsigned long>(p[c]) * p[3];  // clear pixels have no colour
                    alpha += p[3];
                }
            uint8_t* d = &out[(size_t(y + (px - dh) / 2) * size_t(px) + size_t(x + (px - dw) / 2)) * 4];
            for (int c = 0; c < 3; ++c) d[c] = alpha ? uint8_t(sum[c] / alpha) : 0;
            d[3] = uint8_t(alpha / n);
        }
    return out;
}

NVGcolor edgeColor(const uint8_t* rgba, int px) {
    unsigned long sum[3] = {0, 0, 0}, n = 0;
    auto add = [&](int x, int y) {
        const uint8_t* p = rgba + (size_t(y) * size_t(px) + size_t(x)) * 4;
        for (int c = 0; c < 3; ++c) sum[c] += p[c];
        ++n;
    };
    for (int i = 0; i < px; ++i) {
        add(i, 0);
        add(i, px - 1);
        add(0, i);
        add(px - 1, i);
    }
    return nvgRGB(uint8_t(sum[0] / n), uint8_t(sum[1] / n), uint8_t(sum[2] / n));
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

Icon IconCache::get(const std::string& key, const IconSource& src, int px) {
    std::string id = key + "@" + std::to_string(px);
    Entry& e = entries_[id];
    e.lastUsed = frame_;
    if (e.icon.image || e.failed || e.queued) return e.icon;
    e.queued = true;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        jobs_.push_back({id, src, px});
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
        if (d.rgba.empty()) {
            e.failed = true;
            continue;
        }
        e.icon.image = nvgCreateImageRGBA(vg_, d.px, d.px, 0, d.rgba.data());
        e.icon.edge = d.edge;
        e.bytes = d.rgba.size();
        bytes_ += e.bytes;
    }
    if (bytes_ > budget_) evict();
    return !done.empty();
}

void IconCache::retryFailed() {
    for (auto it = entries_.begin(); it != entries_.end();)
        if (it->second.failed) it = entries_.erase(it);
        else ++it;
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
        Done d {job.id, job.px, {}, {}};
        std::vector<uint8_t> jpeg;
        if (readSource(job.src, jpeg)) {
            int w = 0, h = 0, n = 0;
            uint8_t* pixels = stbi_load_from_memory(jpeg.data(), int(jpeg.size()), &w, &h, &n, 4);
            if (pixels && w > 0 && h > 0 && w <= 4096 && h <= 4096) {
                const bool logo = job.src.realPath.find("/sgdb-logo-") != std::string::npos;
                const int px = std::min(job.px, logo ? std::max(w, h) : std::min(w, h));  // never upscale on the CPU
                d.px = px;
                d.rgba = logo ? fitWhole(pixels, w, h, px)
                         : (w == px && h == px) ? std::vector<uint8_t>(pixels, pixels + size_t(w) * size_t(h) * 4)
                                              : resize(pixels, w, h, px);
                d.edge = edgeColor(d.rgba.data(), px);
            }
            if (pixels) stbi_image_free(pixels);
        }
        if (d.rgba.empty()) LOG("icon: could not load %s", job.id.c_str());
        {
            std::lock_guard<std::mutex> lock(mutex_);
            done_.push_back(std::move(d));
        }
        --inFlight_;
    }
}

}  // namespace ltnx
