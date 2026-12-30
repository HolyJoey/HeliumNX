// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Icons and artwork: decoded on two worker threads at the size they are shown,
// uploaded to the GPU on the main thread, least recently used dropped first.
// What fills the screen goes first, then the newest request, then what may be needed next.
#pragma once

#include <nanovg.h>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "gfx/pixels.hpp"

namespace ltnx {

struct IconSource {
    std::string realPath;  // file holding the JPEG
    uint64_t offset = 0;
    uint64_t size = 0;     // 0 = the whole file
    std::shared_ptr<const std::vector<uint8_t>> bytes;  // or the JPEG itself
};

struct Icon {
    int image = 0;          // NanoVG image, 0 if not ready
    int w = 0, h = 0;       // its size in pixels
    NVGcolor edge {};       // average colour of its border
    bool failed = false;    // it cannot be read
};

enum class Fit {
    Square,  // the middle square
    Whole,   // all of it, in the middle of a clear square
    Crop,    // fills the size, cut off
    Inside,  // all of it, at most this size
    Logo,    // as Inside, without a plain black or white background
    Soft, Strong  // a blurred background, for the whole screen
};

class IconCache {
public:
    // threadSetup runs first on each worker thread, 0 and 1 (Platform::setupWorkerThread). Only the
    // second one prepares what may be needed next, so the first is free for what is asked for now.
    IconCache(NVGcontext* vg, size_t budgetBytes, const std::function<void(int)>& threadSetup = {});
    ~IconCache();  // stops the workers and frees every image

    // Main thread. Returns the icon if loaded, else queues it and returns image 0.
    // key must be unique per source; px is the edge length it is drawn at.
    Icon get(const std::string& key, const IconSource& src, int px, Fit fit = Fit::Square);
    // The same for other shapes. The size does not matter for the blurred ones.
    Icon get(const std::string& key, const IconSource& src, int w, int h, Fit fit);

    // Not needed any more: takes it out of the queue if no worker has started on it.
    void cancel(const std::string& key, int w, int h, Fit fit);
    // What may be needed next, most likely first. Replaces the list from before; what is on it stays loaded.
    struct Want {
        std::string key;
        IconSource src;
        int w, h;
        Fit fit;
    };
    void prepare(const std::vector<Want>& wants);

    // Main thread: call before drawing each frame (for least-recently-used).
    void beginFrame();
    // Main thread, once per loop: uploads finished icons. True if any arrived.
    bool pump();
    // Forget failed loads so they are tried again (after a rescan wrote new icons).
    void retryFailed();
    // Forgets every size of a key: the file behind it changed. Not between beginFrame() and the end of a frame.
    void forget(const std::string& key);

    // Frees every picture and forgets what was asked for. They load again when they are drawn. Not between
    // beginFrame() and the end of a frame.
    void dropAll();
    // The same for only the pictures that were not in the last frame.
    void dropUnused() { evict(0); }

    bool busy();
    size_t count() const { return entries_.size(); }
    size_t bytes() const { return bytes_; }

private:
    struct Entry {
        Icon icon;
        size_t bytes = 0;
        uint64_t lastUsed = 0;
        bool queued = false;
        bool later = false;  // queued in later_
    };
    struct Job {
        std::string id;  // key + "@" + size and fit
        IconSource src;
        int w, h;
        Fit fit;
    };
    struct Done {
        std::string id;
        Pixels pixels;  // empty if decoding failed
        NVGcolor edge;
    };

    void work(bool prepares);
    void evict(size_t until);

    NVGcontext* vg_;
    size_t budget_;
    size_t bytes_ = 0;
    uint64_t frame_ = 0;
    std::unordered_map<std::string, Entry> entries_;

    std::vector<std::string> wanted_;  // ids of the last prepare()

    std::thread workers_[2];
    std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<Job> jobs_;   // asked for now: the newest is at the back
    std::deque<Job> later_;  // from prepare(), in order
    std::vector<Done> done_;
    bool stop_ = false;
    std::atomic<int> inFlight_ {0};
};

}  // namespace ltnx
