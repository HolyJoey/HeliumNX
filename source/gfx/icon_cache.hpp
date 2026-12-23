// Icons for tiles: decoded on a worker thread at the size they are shown,
// uploaded to the GPU on the main thread, least recently used dropped first.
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

namespace ltnx {

struct IconSource {
    std::string realPath;  // file holding the JPEG
    uint64_t offset = 0;
    uint64_t size = 0;     // 0 = the whole file
    std::shared_ptr<const std::vector<uint8_t>> bytes;  // or the JPEG itself
};

struct Icon {
    int image = 0;          // NanoVG image, 0 if not ready
    NVGcolor edge {};       // average colour of the icon's border, for wide tiles
};

class IconCache {
public:
    // threadSetup runs first on the worker thread (Platform::setupWorkerThread).
    IconCache(NVGcontext* vg, size_t budgetBytes, std::function<void()> threadSetup = {});
    ~IconCache();  // stops the worker and frees every image

    // Main thread. Returns the icon if loaded, else queues it and returns image 0.
    // key must be unique per source; px is the edge length it is drawn at.
    Icon get(const std::string& key, const IconSource& src, int px);

    // Main thread: call before drawing each frame (for least-recently-used).
    void beginFrame() { ++frame_; }
    // Main thread, once per loop: uploads finished icons. True if any arrived.
    bool pump();
    // Forget failed loads so they are tried again (after a rescan wrote new icons).
    void retryFailed();

    bool busy();
    size_t count() const { return entries_.size(); }
    size_t bytes() const { return bytes_; }

private:
    struct Entry {
        Icon icon;
        size_t bytes = 0;
        uint64_t lastUsed = 0;
        bool failed = false;
        bool queued = false;
    };
    struct Job {
        std::string id;  // key + "@" + px
        IconSource src;
        int px;
    };
    struct Done {
        std::string id;
        int px;
        std::vector<uint8_t> rgba;  // empty if decoding failed
        NVGcolor edge;
    };

    void work();
    void evict();

    NVGcontext* vg_;
    size_t budget_;
    size_t bytes_ = 0;
    uint64_t frame_ = 0;
    std::unordered_map<std::string, Entry> entries_;

    std::thread worker_;
    std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<Job> jobs_;
    std::vector<Done> done_;
    bool stop_ = false;
    std::atomic<int> inFlight_ {0};
};

}  // namespace ltnx
