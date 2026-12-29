// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/mtp.hpp"

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <deque>
#include <thread>
#include <utility>

#ifdef __SWITCH__
#include <switch.h>
#else
#include <random>
#endif

#include "core/log.hpp"
#include "core/fs.hpp"
#include "core/installer.hpp"

namespace ltnx::mtp {
namespace {

constexpr size_t kBuf = 1024 * 1024;
constexpr size_t kHeader = 12;
constexpr uint32_t kStorage = 0x00010001;
constexpr uint32_t kTop = 0xFFFFFFFF;  // how the PC names the top folder
constexpr uint32_t kUnknownSize = 0xFFFFFFFF;
constexpr int kDataTimeoutMs = 30000;
constexpr uint64_t kBigFile = 0xFFFFFFFFULL;  // FAT32 holds one byte less than 4 GB

enum Type : uint16_t { kCommand = 1, kData = 2, kResponse = 3 };

enum Op : uint16_t {
    GetDeviceInfo = 0x1001, OpenSession = 0x1002, CloseSession = 0x1003, GetStorageIDs = 0x1004, GetStorageInfo = 0x1005,
    GetNumObjects = 0x1006, GetObjectHandles = 0x1007, GetObjectInfo = 0x1008, GetObject = 0x1009, DeleteObject = 0x100B,
    SendObjectInfo = 0x100C, SendObject = 0x100D, ResetDevice = 0x1010, GetDevicePropDesc = 0x1014, GetDevicePropValue = 0x1015,
    MoveObject = 0x1019, GetPartialObject = 0x101B, GetPartialObject64 = 0x95C1, GetObjectPropsSupported = 0x9801,
    GetObjectPropDesc = 0x9802, GetObjectPropValue = 0x9803, SetObjectPropValue = 0x9804, GetObjectPropList = 0x9805
};
constexpr uint16_t kOps[] = {
    GetDeviceInfo, OpenSession, CloseSession, GetStorageIDs, GetStorageInfo, GetNumObjects, GetObjectHandles, GetObjectInfo,
    GetObject, DeleteObject, SendObjectInfo, SendObject, ResetDevice, GetDevicePropDesc, GetDevicePropValue, MoveObject,
    GetPartialObject, GetPartialObject64, GetObjectPropsSupported, GetObjectPropDesc, GetObjectPropValue, SetObjectPropValue,
    GetObjectPropList};

enum Answer : uint16_t {
    Ok = 0x2001, GeneralError = 0x2002, OperationNotSupported = 0x2005, Incomplete = 0x2007,
    InvalidStorage = 0x2008, InvalidHandle = 0x2009, PropNotSupported = 0x200A, StoreFull = 0x200C, AccessDenied = 0x200F,
    PartialDeletion = 0x2012, InvalidParent = 0x201A, InvalidParameter = 0x201D, ObjectPropNotSupported = 0xA80A,
    GroupNotSupported = 0xA807, DepthNotSupported = 0xA808
};

constexpr uint16_t kFile = 0x3000, kFolder = 0x3001;  // formats: anything, folder
constexpr uint16_t kFriendlyName = 0xD402;

enum Prop : uint16_t {
    StorageId = 0xDC01, Format = 0xDC02, Protection = 0xDC03, Size = 0xDC04, FileName = 0xDC07, Modified = 0xDC09,
    Parent = 0xDC0B, UniqueId = 0xDC41, Name = 0xDC44
};
constexpr uint16_t kProps[] = {StorageId, Format, Protection, Size, FileName, Modified, Parent, UniqueId, Name};
constexpr uint16_t U8 = 2, U16 = 4, U32 = 6, U64 = 8, U128 = 10, Str = 0xFFFF;

using Bytes = std::vector<uint8_t>;
void add(Bytes& b, uint64_t v, int bytes) {
    for (int i = 0; i < bytes; ++i) b.push_back(uint8_t(v >> (8 * i)));
}
template <size_t N>
void addArray(Bytes& b, const uint16_t (&a)[N]) {
    add(b, N, 4);
    for (uint16_t v : a) add(b, v, 2);
}
uint64_t get(const uint8_t* d, int bytes) {
    uint64_t v = 0;
    for (int i = 0; i < bytes; ++i) v |= uint64_t(d[i]) << (8 * i);
    return v;
}

std::string dateOf(int64_t t) {
    const std::time_t at = std::time_t(t);
    std::tm tm {};
    if (t <= 0 || !localtime_r(&at, &tm)) return {};
    char buf[24];
    return std::strftime(buf, sizeof buf, "%Y%m%dT%H%M%S", &tm) ? buf : "";
}

uint16_t typeOf(uint16_t prop) {
    switch (prop) {
        case StorageId: case Parent: return U32;
        case Format: case Protection: return U16;
        case Size: return U64;
        case UniqueId: return U128;
        default: return Str;
    }
}

// Blocks between the USB thread and one that reads or writes the SD card, so
// neither waits for the other: the card works on one block while USB fills the next.
class DiskQueue {
public:
    explicit DiskQueue(int fd) : fd_(fd) {}
    ~DiskQueue() { finish(); }
    DiskQueue(const DiskQueue&) = delete;
    DiskQueue& operator=(const DiskQueue&) = delete;

    void startReading(uint64_t from, uint64_t size, const std::function<void()>& setup) {
        makeBlocks();
        worker_ = std::thread([this, from, size, setup] {
            if (setup) setup();
            uint64_t left = size;
            bool good = lseek(fd_, off_t(from), SEEK_SET) >= 0;
            while (good && left > 0) {
                Block b;
                if (!take(free_, b)) return;
                const ssize_t n = ::read(fd_, b.data.get(), size_t(std::min<uint64_t>(left, kBuf)));
                if (n <= 0) break;
                b.size = size_t(n);
                left -= uint64_t(n);
                give(full_, std::move(b));
            }
            std::lock_guard<std::mutex> lock(mutex_);
            ended_ = true;
            changed_.notify_all();
        });
    }
    size_t read(uint8_t* dst, size_t max) {
        size_t n = 0;
        while (n < max) {
            if (at_ == current_.size) {
                if (current_.data) give(free_, std::move(current_));
                current_ = {};
                at_ = 0;
                if (!take(full_, current_)) break;
            }
            const size_t k = std::min(max - n, current_.size - at_);
            std::memcpy(dst + n, current_.data.get() + at_, k);
            at_ += k, n += k;
        }
        return n;
    }

    void startWriting(const std::function<void()>& setup) {
        makeBlocks();
        writing_ = true;
        worker_ = std::thread([this, setup] {
            if (setup) setup();
            for (Block b; take(full_, b);) {
                size_t at = 0;
                while (good_ && at < b.size) {
                    const ssize_t n = ::write(fd_, b.data.get() + at, b.size - at);
                    if (n <= 0) good_ = false;
                    else at += size_t(n);
                }
                give(free_, std::move(b));
            }
        });
    }
    void write(const uint8_t* src, size_t size) {
        while (size > 0) {
            if (!current_.data && !take(free_, current_)) return;
            const size_t k = std::min(size, kBuf - current_.size);
            std::memcpy(current_.data.get() + current_.size, src, k);
            current_.size += k, src += k, size -= k;
            if (current_.size == kBuf) give(full_, std::move(current_)), current_ = {};
        }
    }
    // Waits for the last block. False if the card refused something.
    bool finish() {
        if (!worker_.joinable()) return good_;
        if (writing_ && current_.data) give(full_, std::move(current_)), current_ = {};
        {
            std::lock_guard<std::mutex> lock(mutex_);
            ended_ = true;
            if (!writing_) quit_ = true;
            changed_.notify_all();
        }
        worker_.join();
        return good_;
    }

private:
    struct Block {
        std::unique_ptr<uint8_t[]> data;
        size_t size = 0;
    };
    void makeBlocks() {
        for (int i = 0; i < 3; ++i) free_.push_back({std::unique_ptr<uint8_t[]>(new uint8_t[kBuf]), 0});
    }
    // Waits for a block. False: there will be no more.
    bool take(std::deque<Block>& from, Block& out) {
        std::unique_lock<std::mutex> lock(mutex_);
        changed_.wait(lock, [&] { return !from.empty() || quit_ || (ended_ && &from == &full_); });
        if (quit_ || from.empty()) return false;
        out = std::move(from.front());
        from.pop_front();
        return true;
    }
    void give(std::deque<Block>& to, Block&& b) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (&to == &free_) b.size = 0;
        to.push_back(std::move(b));
        changed_.notify_all();
    }

    int fd_;
    std::thread worker_;
    std::mutex mutex_;
    std::condition_variable changed_;
    std::deque<Block> free_, full_;
    Block current_;
    size_t at_ = 0;
    bool ended_ = false, quit_ = false, writing_ = false;
    std::atomic<bool> good_ {true};
};

}  // namespace

void addMtpString(Bytes& out, std::string_view s) {
    std::vector<uint16_t> u;
    for (size_t i = 0; i < s.size();) {
        const auto c = uint8_t(s[i]);
        const int n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
        uint32_t v = n == 1 ? c : n ? c & (0x7Fu >> n) : 0xFFFD;
        size_t k = 1;
        for (; int(k) < n && i + k < s.size() && (uint8_t(s[i + k]) >> 6) == 2; ++k) v = (v << 6) | (uint8_t(s[i + k]) & 0x3F);
        if (n && int(k) < n) v = 0xFFFD;
        i += k;
        if (v >= 0x10000) {
            if (u.size() + 2 > 254) break;
            u.push_back(uint16_t(0xD800 + ((v - 0x10000) >> 10)));
            u.push_back(uint16_t(0xDC00 + ((v - 0x10000) & 0x3FF)));
        } else {
            if (u.size() + 1 > 254) break;
            u.push_back(uint16_t(v));
        }
    }
    if (u.empty()) return out.push_back(0);
    out.push_back(uint8_t(u.size() + 1));
    for (uint16_t v : u) add(out, v, 2);
    add(out, 0, 2);
}

std::string readMtpString(const uint8_t* d, size_t n, size_t& at) {
    std::string out;
    if (at >= n) return out;
    const size_t count = d[at++];
    if (at + count * 2 > n) {
        at = n;
        return out;
    }
    for (size_t i = 0; i < count; ++i) {
        uint32_t v = uint32_t(get(d + at + i * 2, 2));
        if (v == 0) break;
        if (v >= 0xD800 && v < 0xDC00 && i + 1 < count) {
            const uint32_t low = uint32_t(get(d + at + i * 2 + 2, 2));
            if (low >= 0xDC00 && low < 0xE000) v = 0x10000 + ((v - 0xD800) << 10) + (low - 0xDC00), ++i;
        }
        if (v >= 0xD800 && v < 0xE000) v = 0xFFFD;
        if (v < 0x80) {
            out += char(v);
        } else if (v < 0x800) {
            out += char(0xC0 | (v >> 6)), out += char(0x80 | (v & 0x3F));
        } else if (v < 0x10000) {
            out += char(0xE0 | (v >> 12)), out += char(0x80 | ((v >> 6) & 0x3F)), out += char(0x80 | (v & 0x3F));
        } else {
            out += char(0xF0 | (v >> 18)), out += char(0x80 | ((v >> 12) & 0x3F));
            out += char(0x80 | ((v >> 6) & 0x3F)), out += char(0x80 | (v & 0x3F));
        }
    }
    at += count * 2;
    return out;
}

bool isGoodName(std::string_view name) {
    if (name.empty() || name.size() > 255 || name == "." || name == "..") return false;
    if (name.back() == ' ' || name.back() == '.') return false;  // FAT drops them: another name than asked for
    for (char c : name)
        if (uint8_t(c) < 0x20 || std::strchr("/\\:*?\"<>|", c)) return false;
    return true;
}

Server::Server(std::string root, Pipe& pipe, Hooks hooks) : root_(std::move(root)), pipe_(pipe), hooks_(std::move(hooks)) {
    buf_ = static_cast<uint8_t*>(std::aligned_alloc(0x1000, kBuf));
}

Server::~Server() { std::free(buf_); }

// ---- What the user sees ----

Activity Server::activity() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return activity_;
}

void Server::setActivity(Activity::Kind kind, const std::string& name, uint64_t total) {
    std::lock_guard<std::mutex> lock(mutex_);
    activity_ = {kind, name, 0, total};
}

void Server::progress(uint64_t done) {
    std::lock_guard<std::mutex> lock(mutex_);
    activity_.done = done;
}

// ---- Containers ----

bool Server::parse(const uint8_t* d, size_t n, Command& c) const {
    if (n < kHeader || n > kHeader + 20 || get(d, 4) != n || get(d + 4, 2) != kCommand) return false;
    c = {};
    c.code = uint16_t(get(d + 6, 2));
    c.id = uint32_t(get(d + 8, 4));
    c.count = int((n - kHeader) / 4);
    for (int i = 0; i < c.count; ++i) c.p[i] = uint32_t(get(d + kHeader + size_t(i) * 4, 4));
    return true;
}

Io Server::respond(const Command& c, uint16_t code, std::initializer_list<uint32_t> params) {
    Bytes b;
    add(b, kHeader + params.size() * 4, 4);
    add(b, kResponse, 2);
    add(b, code, 2);
    add(b, c.id, 4);
    for (uint32_t p : params) add(b, p, 4);
    std::memcpy(buf_, b.data(), b.size());
    return pipe_.write(buf_, b.size(), kDataTimeoutMs);
}

Io Server::sendData(const Command& c, uint64_t size, const std::function<size_t(uint8_t*, size_t)>& more) {
    Bytes h;
    add(h, std::min<uint64_t>(size + kHeader, kUnknownSize), 4);
    add(h, kData, 2);
    add(h, c.code, 2);
    add(h, c.id, 4);
    std::memcpy(buf_, h.data(), kHeader);
    size_t at = kHeader;
    uint64_t left = size;
    do {
        const size_t want = size_t(std::min<uint64_t>(left, kBuf - at));
        const size_t got = want ? more(buf_ + at, want) : 0;
        if (got < want) std::memset(buf_ + at + got, 0, want - got);
        left -= want;
        at += want;
        if (const Io io = pipe_.write(buf_, at, kDataTimeoutMs); io != Io::Ok) return io;
        at = 0;
    } while (left > 0);
    // The PC sees the end by a short packet. No short one: an empty one.
    return (size + kHeader) % pipe_.packetSize() == 0 ? pipe_.write(buf_, 0, kDataTimeoutMs) : Io::Ok;
}

Io Server::sendData(const Command& c, const Bytes& data) {
    size_t at = 0;
    return sendData(c, data.size(), [&](uint8_t* dst, size_t max) {
        const size_t n = std::min(max, data.size() - at);
        std::memcpy(dst, data.data() + at, n);
        at += n;
        return n;
    });
}

Io Server::receiveData(const std::function<void(const uint8_t*, size_t)>& piece, uint64_t& total) {
    total = 0;
    const size_t packet = pipe_.packetSize();
    // One packet first: it holds the size. Asking for more could wait forever.
    size_t got = 0;
    for (int empty = 0; got == 0; ++empty) {
        if (const Io io = pipe_.read(buf_, packet, got, kDataTimeoutMs); io != Io::Ok) return io;
        if (empty > 2) return Io::Timeout;
    }
    if (parse(buf_, got, nextCommand_)) {
        hasNext_ = true;
        return Io::Command;
    }
    if (got < kHeader || get(buf_ + 4, 2) != kData) return Io::Timeout;
    const uint64_t size = get(buf_, 4);
    const bool known = size != kUnknownSize;
    uint64_t left = known ? size - std::min<uint64_t>(size, kHeader) : UINT64_MAX;
    auto take = [&](const uint8_t* d, size_t n) {
        n = size_t(std::min<uint64_t>(n, left));
        if (n) piece(d, n);
        if (known) left -= n;
        total += n;
    };
    take(buf_ + kHeader, got - kHeader);
    if (!known && got != kHeader && got < packet) return Io::Ok;  // (a header on its own is not the end)
    int empty = 0;
    while (left > 0) {
        const size_t want = known ? size_t(std::min<uint64_t>(kBuf, (left + packet - 1) / packet * packet)) : kBuf;
        if (const Io io = pipe_.read(buf_, want, got, kDataTimeoutMs); io != Io::Ok) return io;
        if (got == 0 && !known) break;
        if (got == 0 && ++empty > 2) return Io::Timeout;
        // The PC stopped halfway and goes on with something else.
        if (got < want && got < left && parse(buf_, got, nextCommand_)) {
            hasNext_ = true;
            return Io::Command;
        }
        take(buf_, got);
        if (!known && got < want) break;
    }
    return Io::Ok;
}

Io Server::receiveData(Bytes& data) {
    uint64_t total = 0;
    data.clear();
    return receiveData([&](const uint8_t* d, size_t n) {
        if (data.size() < 65536) data.insert(data.end(), d, d + n);
    }, total);
}

// ---- Objects ----

// The next free handle. A PC may still know handles from before MTP was off, or HeliumNX was started again, and
// ask to delete one: it must never be another file now. So they go on here, and start at a random place.
static uint32_t newHandle() {
    static std::atomic<uint32_t> next {[] {
        uint32_t r = 0;
#ifdef __SWITCH__
        randomGet(&r, sizeof r);
#else
        r = std::random_device {}();
#endif
        return r;
    }()};
    for (;;)
        if (const uint32_t h = next++; h != 0 && h != kTop) return h;
}

// What a file is called for good: a PC uses it to find the file again next time. Made of its path.
static std::array<uint64_t, 2> uniqueId(const std::string& path) {
    std::array<uint64_t, 2> id {0xCBF29CE484222325ULL, 0x9AE16A3B2F90404FULL};  // FNV-1a, from two starts
    for (const char c : path)
        for (uint64_t& h : id) h = (h ^ uint8_t(c)) * 0x100000001B3ULL;
    return id;
}

uint32_t Server::handleOf(uint32_t parent, const std::string& name, bool dir) {
    auto& names = children_[parent];
    if (const auto it = names.find(name); it != names.end()) {
        objects_[it->second].dir = dir;
        return it->second;
    }
    uint32_t h = newHandle();
    while (objects_.count(h)) h = newHandle();
    objects_[h] = {parent, name, dir};
    names[name] = h;
    return h;
}

void Server::forget(uint32_t handle) {
    std::vector<uint32_t> todo {handle};
    if (const auto it = objects_.find(handle); it != objects_.end())
        if (const auto in = children_.find(it->second.parent); in != children_.end()) in->second.erase(it->second.name);
    while (!todo.empty()) {
        const uint32_t h = todo.back();
        todo.pop_back();
        if (const auto it = children_.find(h); it != children_.end()) {
            for (const auto& [name, child] : it->second) todo.push_back(child);
            children_.erase(it);
        }
        objects_.erase(h);
    }
}

bool Server::pathOf(uint32_t handle, std::string& path) const {
    path.clear();
    for (int depth = 0; handle != 0; ++depth) {
        const auto it = objects_.find(handle);
        if (it == objects_.end() || depth > 64) return false;
        path.insert(0, "/" + it->second.name);
        handle = it->second.parent;
    }
    return true;
}

Server::Info Server::infoOf(uint32_t handle) const {
    Info i;
    std::string path;
    struct stat st {};
    if (!pathOf(handle, path)) return i;
    if (hooks_.inbox) {
        const auto it = objects_.find(handle);
        i.ok = true, i.dir = !handle || it->second.dir;
        if (const auto size = taken_.find(handle); size != taken_.end()) i.size = size->second;
        i.modified = int64_t(std::time(nullptr));
        return i;
    }
    if (stat(real(path).c_str(), &st) != 0) {  // the Switch does not say anything about a file that is being written: our own log
        std::string own;
        if (hooks_.readOwn && hooks_.readOwn(path, own)) i.ok = true, i.size = own.size(), i.modified = int64_t(std::time(nullptr));
        return i;
    }
    i.ok = true;
    i.dir = S_ISDIR(st.st_mode);
    i.size = i.dir ? 0 : uint64_t(st.st_size);
    i.modified = int64_t(st.st_mtime);
    return i;
}

bool Server::list(uint32_t parent, std::vector<uint32_t>& out) {
    std::string path;
    if (!pathOf(parent, path)) return false;
    if (hooks_.inbox) {  // what the PC put there, so that it finds it again
        if (const auto it = children_.find(parent); it != children_.end())
            for (const auto& [name, h] : it->second) out.push_back(h);
        return true;
    }
    DIR* d = opendir(real(path).c_str());
    if (!d) return false;
    std::unordered_map<std::string, uint32_t> gone;
    if (const auto it = children_.find(parent); it != children_.end()) gone = it->second;
    while (const dirent* e = readdir(d)) {
        const std::string name = e->d_name;
        if (name == "." || name == "..") continue;
        bool dir = e->d_type == DT_DIR;
        if (e->d_type != DT_DIR && e->d_type != DT_REG) {
            struct stat st {};
            if (stat(real(fs::join(path, name)).c_str(), &st) != 0) continue;
            dir = S_ISDIR(st.st_mode);
        }
        out.push_back(handleOf(parent, name, dir));
        gone.erase(name);
    }
    closedir(d);
    for (const auto& [name, h] : gone)
        if (h != upload_.handle) forget(h);
    return true;
}

// ---- Descriptions ----

Bytes Server::deviceInfo() const {
    static constexpr uint16_t kDeviceProps[] = {kFriendlyName};
    static constexpr uint16_t kFormats[] = {kFile, kFolder};
    Bytes b;
    add(b, 100, 2);
    add(b, 6, 4);  // Microsoft: MTP
    add(b, 100, 2);
    addMtpString(b, "microsoft.com: 1.0;");
    add(b, 0, 2);
    addArray(b, kOps);
    add(b, 0, 4);  // no events
    addArray(b, kDeviceProps);
    add(b, 0, 4);  // takes no pictures
    addArray(b, kFormats);
    addMtpString(b, "Nintendo");
    addMtpString(b, "Nintendo Switch");
    addMtpString(b, "1.0");
    addMtpString(b, "HeliumNX");  // not the console's own serial number
    return b;
}

Bytes Server::storageInfo() const {
    struct statvfs v {};
    uint64_t total = 0, free = 0;
    if (hooks_.inbox) hooks_.inbox->space(free, total);
    else if (statvfs(real("").c_str(), &v) == 0) total = uint64_t(v.f_blocks) * v.f_frsize, free = uint64_t(v.f_bavail) * v.f_frsize;
    Bytes b;
    add(b, 4, 2);  // removable memory
    add(b, 2, 2);  // folders
    add(b, 0, 2);  // read and write
    add(b, total, 8);
    add(b, free, 8);
    add(b, 0xFFFFFFFF, 4);
    addMtpString(b, hooks_.inbox ? "Install NSP here" : "SD card");
    addMtpString(b, "");
    return b;
}

Bytes Server::objectInfo(uint32_t handle, const Info& i) const {
    const Object& o = objects_.at(handle);
    Bytes b;
    add(b, kStorage, 4);
    add(b, i.dir ? kFolder : kFile, 2);
    add(b, 0, 2);
    add(b, std::min<uint64_t>(i.size, 0xFFFFFFFF), 4);
    for (int k = 0; k < 26; ++k) b.push_back(0);  // no thumbnail, not a picture
    add(b, o.parent, 4);
    add(b, i.dir ? 1 : 0, 2);
    add(b, 0, 4);
    add(b, 0, 4);
    addMtpString(b, o.name);
    addMtpString(b, dateOf(i.modified));
    addMtpString(b, dateOf(i.modified));
    addMtpString(b, "");
    return b;
}

Bytes Server::propDesc(uint16_t prop) {
    Bytes b;
    const uint16_t type = typeOf(prop);
    add(b, prop, 2);
    add(b, type, 2);
    add(b, prop == FileName ? 1 : 0, 1);  // renaming is the one change
    if (type == Str) addMtpString(b, "");
    else add(b, 0, type == U16 ? 2 : type == U32 ? 4 : 8);
    if (type == U128) add(b, 0, 8);
    add(b, 0, 4);
    add(b, 0, 1);
    return b;
}

bool Server::propValue(uint32_t handle, const Info& i, uint16_t prop, Bytes& out) const {
    const Object& o = objects_.at(handle);
    switch (prop) {
        case StorageId: add(out, kStorage, 4); return true;
        case Format: add(out, i.dir ? kFolder : kFile, 2); return true;
        case Protection: add(out, 0, 2); return true;
        case Size: add(out, i.size, 8); return true;
        case FileName:
        case Name: addMtpString(out, o.name); return true;
        case Modified: addMtpString(out, dateOf(i.modified)); return true;
        case Parent: add(out, o.parent, 4); return true;
        case UniqueId: {
            std::string path;
            if (!pathOf(handle, path)) return false;
            for (const uint64_t part : uniqueId(path)) add(out, part, 8);
            return true;
        }
        default: return false;
    }
}

// ---- Commands ----

Io Server::getHandles(const Command& c, bool onlyCount) {
    if (c.p[0] != kStorage && c.p[0] != 0xFFFFFFFF) return respond(c, InvalidStorage);
    // Top folder: 0xFFFFFFFF. 0 would be everything on the card: the top folder as well.
    const uint32_t parent = c.p[2] == kTop ? 0 : c.p[2];
    std::vector<uint32_t> all, out;
    if (!list(parent, all)) return respond(c, InvalidParent);
    for (uint32_t h : all)
        if (c.p[1] == 0 || c.p[1] == 0xFFFFFFFF || c.p[1] == (objects_[h].dir ? kFolder : kFile)) out.push_back(h);
    if (onlyCount) return respond(c, Ok, {uint32_t(out.size())});
    Bytes b;
    add(b, out.size(), 4);
    for (uint32_t h : out) add(b, h, 4);
    if (const Io io = sendData(c, b); io != Io::Ok) return io;
    return respond(c, Ok);
}

Io Server::getPropList(const Command& c) {
    const uint32_t handle = c.p[0], depth = c.p[4];
    if (c.p[3] != 0 && c.p[2] == 0) return respond(c, GroupNotSupported);
    if (depth > 1) return respond(c, DepthNotSupported);
    std::vector<uint32_t> which;
    if (depth == 1 || handle == 0 || handle == kTop) {
        if (!list(handle == kTop ? 0 : handle, which)) return respond(c, InvalidHandle);
    } else {
        which.push_back(handle);
    }
    const auto prop = uint16_t(c.p[2]);
    if (c.p[2] != 0xFFFFFFFF && std::find(std::begin(kProps), std::end(kProps), prop) == std::end(kProps)) return respond(c, ObjectPropNotSupported);
    Bytes b;
    uint32_t count = 0;
    add(b, 0, 4);
    for (uint32_t h : which) {
        const Info i = infoOf(h);
        if (!i.ok) {
            if (depth == 0 && which.size() == 1) return respond(c, InvalidHandle);
            continue;
        }
        for (uint16_t p : kProps) {
            if (c.p[2] != 0xFFFFFFFF && p != prop) continue;
            add(b, h, 4);
            add(b, p, 2);
            add(b, typeOf(p), 2);
            propValue(h, i, p, b);
            ++count;
        }
    }
    for (int k = 0; k < 4; ++k) b[size_t(k)] = uint8_t(count >> (8 * k));
    if (const Io io = sendData(c, b); io != Io::Ok) return io;
    return respond(c, Ok);
}

Io Server::getObject(const Command& c, uint64_t from, uint64_t max, bool partial) {
    const Info i = infoOf(c.p[0]);
    std::string path;
    if (!i.ok || i.dir || !pathOf(c.p[0], path)) return respond(c, InvalidHandle);
    if (hooks_.inbox) return respond(c, AccessDenied);  // it is installed, not kept
    std::string own;
    if (hooks_.readOwn && hooks_.readOwn(path, own)) {
        if (from > own.size()) return respond(c, InvalidParameter);
        const size_t size = size_t(std::min<uint64_t>(max, own.size() - from));
        if (const Io io = sendData(c, Bytes(own.begin() + long(from), own.begin() + long(from + size))); io != Io::Ok) return io;
        return partial ? respond(c, Ok, {uint32_t(size)}) : respond(c, Ok);
    }
    if (from > i.size) return respond(c, InvalidParameter);
    const uint64_t size = std::min(max, i.size - from);
    const int fd = ::open(real(path).c_str(), O_RDONLY);
    if (fd < 0) return respond(c, AccessDenied);
    if (size > kBuf) setActivity(Activity::Kind::Sending, objects_[c.p[0]].name, size);
    uint64_t done = 0;
    Io io;
    {
        DiskQueue disk(fd);
        if (size > kBuf) disk.startReading(from, size, hooks_.threadSetup);
        else if (from) lseek(fd, off_t(from), SEEK_SET);
        io = sendData(c, size, [&](uint8_t* dst, size_t n) {
            size_t got = 0;
            if (size > kBuf) {
                got = disk.read(dst, n);
                progress(done + got);
            } else {
                while (got < n) {
                    const ssize_t k = ::read(fd, dst + got, n - got);
                    if (k <= 0) break;
                    got += size_t(k);
                }
            }
            done += got;
            return got;
        });
    }
    ::close(fd);
    setActivity(Activity::Kind::None);
    if (io != Io::Ok) return io;
    if (done < size) return respond(c, Incomplete);
    return partial ? respond(c, Ok, {uint32_t(size)}) : respond(c, Ok);
}

Io Server::sendObjectInfo(const Command& c) {
    Bytes d;
    if (const Io io = receiveData(d); io != Io::Ok) return io;
    if (upload_.handle) {  // announced, but its data never came
        forget(upload_.handle);
        upload_ = {};
    }
    if (c.p[0] != 0 && c.p[0] != kStorage) return respond(c, InvalidStorage);
    if (d.size() < 53) return respond(c, InvalidParameter);
    const uint32_t parent = c.p[1] == kTop ? 0 : c.p[1];
    std::string folder;
    if (!pathOf(parent, folder) || (parent && !infoOf(parent).dir)) return respond(c, InvalidParent);
    const bool dir = get(d.data() + 4, 2) == kFolder;
    const uint64_t size = get(d.data() + 8, 4);
    size_t at = 52;
    std::string name = readMtpString(d.data(), d.size(), at);
    if (!isGoodName(name)) return respond(c, InvalidParameter);
    if (hooks_.inbox) {
        std::string why;
        if (!dir && !hooks_.inbox->accepts(name, size == kUnknownSize ? 0 : size, why)) return respond(c, AccessDenied);
        const uint32_t h = handleOf(parent, name, dir);
        if (!dir) upload_ = {h, size, size != kUnknownSize};
        return respond(c, Ok, {kStorage, parent ? parent : kTop, h});
    }
    const std::string path = folder + "/" + name;
    struct stat st {};
    const bool there = stat(real(path).c_str(), &st) == 0;
    if (there && S_ISDIR(st.st_mode) != dir) return respond(c, AccessDenied);
    if (there) name = nameOnCard(folder, name);
    if (dir) {
        if (!there && mkdir(real(path).c_str(), 0777) != 0) return respond(c, AccessDenied);
        if (!there) ++changes_;
        return respond(c, Ok, {kStorage, parent ? parent : kTop, handleOf(parent, name, true)});
    }
    struct statvfs v {};
    if (size != kUnknownSize && statvfs(real("").c_str(), &v) == 0 && uint64_t(v.f_bavail) * v.f_frsize < size) return respond(c, StoreFull);
    upload_.handle = handleOf(parent, name, false);
    upload_.size = size;
    upload_.sizeKnown = size != kUnknownSize;
    if (size == 0 && !there) {  // some PCs send nothing more for an empty file
        if (FILE* f = std::fopen(real(path).c_str(), "wb")) std::fclose(f), ++changes_;
    }
    return respond(c, Ok, {kStorage, parent ? parent : kTop, upload_.handle});
}

// The Switch does not rename over a file. The old one goes aside first, and comes back if the new one cannot be put there.
bool Server::putInPlace(const std::string& part, const std::string& to) const {
    const std::string aside = real(kAside);
    struct stat st {};
    const bool old = stat(to.c_str(), &st) == 0;
    std::remove(aside.c_str());
    if (old && std::rename(to.c_str(), aside.c_str()) != 0) return false;  // in use
    if (std::rename(part.c_str(), to.c_str()) != 0) {
        if (old && std::rename(aside.c_str(), to.c_str()) != 0) LOG("usb: %s could not be put back, it is %s", to.c_str(), kAside);
        return false;
    }
    std::remove(aside.c_str());
    return true;
}

// Capitals make no difference on the card: a PC that asks for "saves" gets the "Saves" that is there, with the same number.
std::string Server::nameOnCard(const std::string& folder, const std::string& name) const {
    std::string found = name;
    DIR* d = opendir(real(folder).c_str());
    if (!d) return found;
    while (const dirent* e = readdir(d)) {
        if (name == e->d_name) {
            found = name;
            break;
        }
        if (strcasecmp(name.c_str(), e->d_name) == 0) found = e->d_name;
    }
    closedir(d);
    return found;
}

Io Server::sendObject(const Command& c) {
    const Upload up = upload_;
    std::string path;
    if (!up.handle || !pathOf(up.handle, path)) {
        uint64_t total = 0;
        if (const Io io = receiveData([](const uint8_t*, size_t) {}, total); io != Io::Ok) return io;
        return respond(c, GeneralError);
    }
    if (hooks_.inbox) return sendToInbox(c);
    // Into a file of our own first: the old one stays until the new one is complete.
    const std::string part = real(kPart);
    mkdir(real("/config").c_str(), 0777), mkdir(real("/config/HeliumNX").c_str(), 0777), mkdir(real(kPartDir).c_str(), 0777);
    std::remove(part.c_str());
    const bool big = (!up.sizeKnown || up.size >= kBigFile) && hooks_.createBig && hooks_.createBig(part);
    const int fd = ::open(part.c_str(), big ? O_WRONLY : O_WRONLY | O_CREAT | O_TRUNC, 0666);
    bool good = fd >= 0;
    // The space first: faster than letting the file grow.
    if (good && up.sizeKnown && up.size > kBuf) good = ftruncate(fd, off_t(up.size)) == 0;
    setActivity(Activity::Kind::Receiving, objects_[up.handle].name, up.sizeKnown ? up.size : 0);
    uint64_t total = 0, seen = 0;
    Io io;
    {
        DiskQueue disk(fd);
        const bool threaded = good && (!up.sizeKnown || up.size > kBuf);
        if (threaded) disk.startWriting(hooks_.threadSetup);
        io = receiveData([&](const uint8_t* d, size_t n) {
            seen += n;
            progress(seen);
            if (threaded) disk.write(d, n);
            else if (good) good = ::write(fd, d, n) == ssize_t(n);
        }, total);
        good = disk.finish() && good;
    }
    if (fd >= 0) good = ::close(fd) == 0 && good;
    setActivity(Activity::Kind::None);
    const bool complete = io == Io::Ok && (!up.sizeKnown || total == up.size);
    uint16_t code = Ok;
    if (!good) code = StoreFull;
    else if (!complete) code = Incomplete;
    if (code == Ok) {
        if (hooks_.beforeChange) hooks_.beforeChange(path);
        if (!putInPlace(part, real(path))) code = AccessDenied;
    }
    upload_ = {};
    if (code != Ok) {
        std::remove(part.c_str());
        LOG("usb: %s not received (0x%x)", path.c_str(), code);
        if (!infoOf(up.handle).ok) forget(up.handle);
    } else {
        ++changes_;
    }
    if (io != Io::Ok) return io;
    return respond(c, code);
}

// The file goes on to the installer while it comes in. When that says no, the rest is let go by: the PC does
// not listen before it has sent everything.
Io Server::sendToInbox(const Command& c) {
    const Upload up = std::exchange(upload_, {});
    const std::string name = objects_[up.handle].name;
    std::string why;
    const bool begun = hooks_.inbox->begin(name, up.sizeKnown ? up.size : 0, why);
    bool good = begun;
    uint64_t total = 0, seen = 0;
    setActivity(Activity::Kind::Receiving, name, up.sizeKnown ? up.size : 0);
    const Io io = receiveData([&](const uint8_t* d, size_t n) {
        progress(seen += n);
        good = good && hooks_.inbox->write(d, n);
    }, total);
    const bool complete = io == Io::Ok && (!up.sizeKnown || total == up.size);
    if (begun) good = hooks_.inbox->end(complete, why) && good;
    setActivity(Activity::Kind::None);
    if (good) taken_[up.handle] = total;
    else forget(up.handle);
    if (io != Io::Ok) return io;
    return respond(c, good ? Ok : complete ? GeneralError : Incomplete);
}

bool Server::removeTree(const std::string& path, int depth) {
    struct stat st {};
    if (stat(real(path).c_str(), &st) != 0) return false;
    if (!S_ISDIR(st.st_mode)) return std::remove(real(path).c_str()) == 0;
    if (depth > 64) return false;
    std::vector<std::string> names;  // first all of them: a folder that changes while it is read can skip some
    DIR* d = opendir(real(path).c_str());
    if (!d) return false;
    while (const dirent* e = readdir(d))
        if (std::strcmp(e->d_name, ".") != 0 && std::strcmp(e->d_name, "..") != 0) names.emplace_back(e->d_name);
    closedir(d);
    bool all = true;
    for (const auto& n : names) all = removeTree(fs::join(path, n), depth + 1) && all;
    return all && rmdir(real(path).c_str()) == 0;
}

// What the PC deletes and moves is in the log: should something be missing one day, it says why.
void Server::note(const std::string& what) {
    constexpr int kMost = 300;
    if (noted_ < kMost) LOG("usb: the PC %s", what.c_str());
    if (noted_ == kMost) LOG("usb: more of these are not written down");
    if (noted_ <= kMost) ++noted_;
}

// The folders with everything that is installed: /Nintendo, /emuMMC, and in there each emuMMC and its own Nintendo
// folder. One wrong click on a PC would take all games. What is in them can still be deleted.
bool Server::holdsGames(const std::string& path) {
    const auto same = [](std::string_view a, const char* b) { return a.size() == std::strlen(b) && strncasecmp(a.data(), b, a.size()) == 0; };
    std::vector<std::string_view> parts;
    for (std::string_view rest = path; !rest.empty();) {
        rest.remove_prefix(1);  // the slash
        const size_t end = std::min(rest.find('/'), rest.size());
        parts.push_back(rest.substr(0, end));
        rest.remove_prefix(end);
    }
    if (parts.size() == 1) return same(parts[0], "Nintendo") || same(parts[0], "emuMMC");
    if (parts.empty() || !same(parts[0], "emuMMC")) return false;
    return parts.size() == 2 || (parts.size() == 3 && same(parts[2], "Nintendo"));
}

Io Server::deleteObject(const Command& c) {
    std::string path;
    // 0 and 0xFFFFFFFF mean the whole card: never.
    if (c.p[0] == 0 || c.p[0] == kTop) return respond(c, AccessDenied);
    const Info i = infoOf(c.p[0]);
    if (!i.ok || !pathOf(c.p[0], path) || path.empty()) return respond(c, InvalidHandle);
    if (hooks_.inbox) {  // off the list, what was installed stays
        forget(c.p[0]);
        return respond(c, Ok);
    }
    if (i.dir && holdsGames(path)) {
        LOG("usb: the PC wanted to delete %s, with the games in it: refused", path.c_str());
        return respond(c, AccessDenied);
    }
    if (hooks_.beforeChange) hooks_.beforeChange(path);
    note("deletes " + path + (i.dir ? ", a folder" : ""));
    const bool done = removeTree(path, 0);
    ++changes_;
    if (!done) {
        LOG("usb: could not delete all of %s", path.c_str());
        return respond(c, i.dir ? PartialDeletion : AccessDenied);
    }
    forget(c.p[0]);
    return respond(c, Ok);
}

bool Server::renameTo(uint32_t handle, uint32_t parent, const std::string& name) {
    std::string from, folder;
    if (hooks_.inbox) return false;
    if (handle == 0 || !isGoodName(name) || !pathOf(handle, from) || !pathOf(parent, folder)) return false;
    for (uint32_t h = parent; h != 0; h = objects_[h].parent)
        if (h == handle) return false;  // into itself
    const std::string to = folder + "/" + name;
    if (to == from) return true;
    struct stat a {}, b {};
    // Taken already? Another case of the same name is the same file on FAT.
    const bool sameButCase = to.size() == from.size() && strcasecmp(to.c_str(), from.c_str()) == 0;
    if (stat(real(from).c_str(), &a) != 0 || (!sameButCase && stat(real(to).c_str(), &b) == 0)) return false;
    if (hooks_.beforeChange) hooks_.beforeChange(from);
    note("moves " + from + " to " + to);
    if (std::rename(real(from).c_str(), real(to).c_str()) != 0) return false;
    Object& o = objects_[handle];
    // Something of that name that is gone by now: its number must not reach this one.
    if (const auto it = children_[parent].find(name); it != children_[parent].end() && it->second != handle) forget(it->second);
    children_[o.parent].erase(o.name);
    o.parent = parent;
    o.name = name;
    children_[parent][name] = handle;
    ++changes_;
    return true;
}

Io Server::moveObject(const Command& c) {
    if (c.p[1] != kStorage) return respond(c, InvalidStorage);
    const uint32_t parent = c.p[2] == kTop ? 0 : c.p[2];
    if (!infoOf(c.p[0]).ok || !objects_.count(c.p[0])) return respond(c, InvalidHandle);
    if (!infoOf(parent).dir) return respond(c, InvalidParent);
    const std::string name = objects_[c.p[0]].name;
    return respond(c, renameTo(c.p[0], parent, name) ? Ok : AccessDenied);
}

Io Server::setProp(const Command& c) {
    Bytes d;
    if (const Io io = receiveData(d); io != Io::Ok) return io;
    if (!objects_.count(c.p[0])) return respond(c, InvalidHandle);
    if (c.p[1] != FileName) return respond(c, std::find(std::begin(kProps), std::end(kProps), uint16_t(c.p[1])) != std::end(kProps) ? AccessDenied : ObjectPropNotSupported);
    size_t at = 0;
    const std::string name = readMtpString(d.data(), d.size(), at);
    if (!isGoodName(name)) return respond(c, InvalidParameter);
    return respond(c, renameTo(c.p[0], objects_[c.p[0]].parent, name) ? Ok : AccessDenied);
}

Io Server::run(const Command& c) {
    auto send = [&](const Bytes& b) {
        const Io io = sendData(c, b);
        return io == Io::Ok ? respond(c, Ok) : io;
    };
    // Commands without a session are answered too: after a hiccup the PC may think it still has one.
    switch (c.code) {
        case GetDeviceInfo: return send(deviceInfo());
        case OpenSession:
            // Also when one is open: the last PC may have gone without closing it.
            upload_ = {};
            LOG("usb: a PC opened the %s", hooks_.inbox ? "installer" : "SD card");
            return respond(c, Ok);
        case CloseSession:
        case ResetDevice: return respond(c, Ok);
        case GetStorageIDs: {
            Bytes b;
            add(b, 1, 4);
            add(b, kStorage, 4);
            return send(b);
        }
        case GetStorageInfo: return c.p[0] == kStorage ? send(storageInfo()) : respond(c, InvalidStorage);
        case GetNumObjects: return getHandles(c, true);
        case GetObjectHandles: return getHandles(c, false);
        case GetObjectInfo: {
            const Info i = infoOf(c.p[0]);
            return i.ok && objects_.count(c.p[0]) ? send(objectInfo(c.p[0], i)) : respond(c, InvalidHandle);
        }
        case GetObject: return getObject(c, 0, UINT64_MAX, false);
        case GetPartialObject: return getObject(c, c.p[1], c.p[2], true);
        case GetPartialObject64: return getObject(c, c.p[1] | uint64_t(c.p[2]) << 32, c.p[3], true);
        case SendObjectInfo: return sendObjectInfo(c);
        case SendObject: return sendObject(c);
        case DeleteObject: return deleteObject(c);
        case MoveObject: return moveObject(c);
        case GetDevicePropDesc: {
            if (c.p[0] != kFriendlyName) return respond(c, PropNotSupported);
            Bytes b;
            add(b, kFriendlyName, 2);
            add(b, Str, 2);
            add(b, 0, 1);
            addMtpString(b, "Nintendo Switch");
            addMtpString(b, "Nintendo Switch");
            add(b, 0, 1);
            return send(b);
        }
        case GetDevicePropValue: {
            if (c.p[0] != kFriendlyName) return respond(c, PropNotSupported);
            Bytes b;
            addMtpString(b, "Nintendo Switch");
            return send(b);
        }
        case GetObjectPropsSupported: {
            Bytes b;
            addArray(b, kProps);
            return send(b);
        }
        case GetObjectPropDesc:
            if (std::find(std::begin(kProps), std::end(kProps), uint16_t(c.p[0])) == std::end(kProps)) return respond(c, ObjectPropNotSupported);
            return send(propDesc(uint16_t(c.p[0])));
        case GetObjectPropValue: {
            const Info i = infoOf(c.p[0]);
            if (!i.ok || !objects_.count(c.p[0])) return respond(c, InvalidHandle);
            Bytes b;
            if (!propValue(c.p[0], i, uint16_t(c.p[1]), b)) return respond(c, ObjectPropNotSupported);
            return send(b);
        }
        case SetObjectPropValue: return setProp(c);
        case GetObjectPropList: return getPropList(c);
        default: return respond(c, OperationNotSupported);
    }
}

void Server::serve() {
    if (!buf_) return;
    upload_ = {};
    hasNext_ = false;
    if (!hooks_.inbox) std::remove(real(kPart).c_str());  // from a transfer that was cut off
    for (;;) {
        Command c;
        if (hasNext_) {
            c = nextCommand_;
            hasNext_ = false;
        } else {
            size_t got = 0;
            const Io io = pipe_.read(buf_, pipe_.packetSize(), got, -1);
            if (io == Io::Gone || io == Io::Stopped) break;
            if (io != Io::Ok || !parse(buf_, got, c)) continue;  // an empty packet, or the rest of something cancelled
        }
        const Io io = run(c);
        if (io == Io::Gone || io == Io::Stopped) break;
        if (io != Io::Ok && io != Io::Command) LOG("usb: 0x%x was cut short (%d)", c.code, int(io));
    }
    setActivity(Activity::Kind::None);
}

}  // namespace ltnx::mtp
