// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "platform/nx/spare_memory.hpp"

#include <malloc.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>

#include "core/log.hpp"
#include "gfx/at_end.hpp"

extern "C" {
extern char* fake_heap_end;        // libnx: malloc never goes past it
extern char* __malloc_sbrk_base;   // newlib: where its first piece starts
extern char __start__, __end__;    // this program
void __malloc_lock(struct _reent*);
void __malloc_unlock(struct _reent*);
}

namespace ltnx {
namespace {

constexpr u64 kStep = 0x200000;       // the heap grows and shrinks by 2 MB
constexpr u64 kKept = 16 * 0x100000;  // room HeliumNX keeps to work with
constexpr u64 kRoomBetween = 4 * 0x100000;  // what malloc can still grow when the end is full
constexpr size_t kLarge = 256 * 1024;  // smaller ones stay at the start
constexpr size_t kPage = 0x1000;

// The pieces at the end, highest first. Everything here only with newlib's lock: malloc's end moves along with them.
struct Piece {
    char* at;
    size_t size;
};
std::array<Piece, 256> pieces;
size_t pieceCount = 0;
char* heapEnd = nullptr;                // where the end is now
std::atomic<char*> lowest {nullptr};    // the lowest piece; nullptr: there are none
thread_local int wanted = 0;            // AtEnd

struct HeapLock {
    HeapLock() { __malloc_lock(_REENT); }
    ~HeapLock() { __malloc_unlock(_REENT); }
    HeapLock(const HeapLock&) = delete;
    HeapLock& operator=(const HeapLock&) = delete;
};

// malloc's memory always lies below the lowest piece.
bool isAtEnd(const void* p) {
    const char* const low = lowest;
    return low && static_cast<const char*>(p) >= low;
}

void setMallocEnd() {
    lowest = pieceCount ? pieces[pieceCount - 1].at : nullptr;
    fake_heap_end = pieceCount ? pieces[pieceCount - 1].at : heapEnd;
}

size_t sizeAtEnd(const void* p) {
    const HeapLock lock;
    for (size_t i = 0; i < pieceCount; ++i)
        if (pieces[i].at == p) return pieces[i].size;
    return 0;
}

void freeAtEnd(void* p) {
    const HeapLock lock;
    for (size_t i = 0; i < pieceCount; ++i) {
        if (pieces[i].at != p) continue;
        std::copy(pieces.begin() + i + 1, pieces.begin() + pieceCount, pieces.begin() + i);
        --pieceCount;
        return setMallocEnd();
    }
}

// The heap ends here from now on.
Result endAt(u64 end) {
    u64 start = 0;
    void* at = nullptr;
    const Result rc = svcGetInfo(&start, InfoType_HeapRegionAddress, CUR_PROCESS_HANDLE, 0);
    return R_FAILED(rc) ? rc : svcSetHeapSize(&at, end - start);
}

}  // namespace

void logHeap() {
    struct Used {
        u64 at, size, first;
    };
    std::array<Used, 12> last {}, large {};
    u64 used = 0, free = 0, n = 0;
    // newlib's pieces lie one after the other: 8 bytes of the one before, the size (its lowest bit: the one before
    // is in use), then what it holds. Nothing may ask for memory here.
    __malloc_lock(_REENT);
    const u64 start = u64(__malloc_sbrk_base), end = u64(sbrk(0));
    const auto sizeAt = [](u64 at) { return *reinterpret_cast<const u64*>(at + 8); };
    for (u64 at = start; at + 32 <= end;) {
        const u64 size = sizeAt(at) & ~u64(3);
        if (size < 32 || size % 16 || at + size + 16 > end) break;  // the free end, or not as expected
        if (sizeAt(at + size) & 1) {
            const Used p {at - start, size, *reinterpret_cast<const u64*>(at + 16)};
            used += size;
            last[n++ % last.size()] = p;
            const auto small = std::min_element(large.begin(), large.end(), [](const Used& a, const Used& b) { return a.size < b.size; });
            if (size > small->size) *small = p;
        } else free += size;
        at += size;
    }
    __malloc_unlock(_REENT);
    LOG("memory: %llu KB in %llu pieces, %llu KB free between them, the end is at %llu KB", static_cast<unsigned long long>(used >> 10), static_cast<unsigned long long>(n),
        static_cast<unsigned long long>(free >> 10), static_cast<unsigned long long>((end - start) >> 10));
    const auto show = [](const char* what, auto& list) {
        std::sort(list.begin(), list.end(), [](const Used& a, const Used& b) { return a.at > b.at; });
        for (const Used& p : list) {
            const u64 code = p.first - u64(&__start__);  // an object's class, when it is one of ours
            if (p.size) LOG("memory: %s: at %llu KB, %llu bytes, %llx", what, static_cast<unsigned long long>(p.at >> 10), static_cast<unsigned long long>(p.size),
                            static_cast<unsigned long long>(code < u64(&__end__ - &__start__) ? code : 0));
        }
    };
    LOG("memory: %llu KB of pictures at the end", static_cast<unsigned long long>(endUsed() >> 10));
    std::array<Piece, 12> high {};
    {
        const HeapLock lock;
        std::copy_n(pieces.begin(), std::min(pieceCount, high.size()), high.begin());
    }
    for (const Piece& p : high)
        if (p.size) LOG("memory: picture: %llu KB below the end, %zu KB", static_cast<unsigned long long>((heapEnd - p.at) >> 10), p.size >> 10);
    show("last", last);
    show("large", large);
}

void* endMalloc(size_t size) {
    size = (size + kPage - 1) & ~(kPage - 1);
    const HeapLock lock;
    if (!heapEnd) heapEnd = fake_heap_end;
    if (!size || !heapEnd || pieceCount == pieces.size()) return nullptr;
    // The first gap from the end that is large enough, else below the lowest one.
    char* top = heapEnd;
    size_t i = 0;
    for (; i < pieceCount; top = pieces[i++].at)
        if (size_t(top - (pieces[i].at + pieces[i].size)) >= size) break;
    if (i == pieceCount && (u64(top) < size || u64(top) - size < u64(sbrk(0)) + kRoomBetween)) return nullptr;
    std::copy_backward(pieces.begin() + i, pieces.begin() + pieceCount, pieces.begin() + pieceCount + 1);
    pieces[i] = {top - size, size};
    ++pieceCount;
    setMallocEnd();
    return top - size;
}

size_t endUsed() {
    const HeapLock lock;
    size_t all = 0;
    for (size_t i = 0; i < pieceCount; ++i) all += pieces[i].size;
    return all;
}

AtEnd::AtEnd() { ++wanted; }
AtEnd::~AtEnd() { --wanted; }

SpareMemory::SpareMemory() {
    malloc_trim(0);  // what is free at the end of malloc's part
    u64 old = 0, end = 0;
    Result rc = 0;
    {
        const HeapLock lock;
        if (!heapEnd) heapEnd = fake_heap_end;
        old = u64(heapEnd);
        end = u64(sbrk(0)) + kKept;  // above this nothing is in use
        if (pieceCount) end = std::max(end, u64(pieces[0].at) + pieces[0].size);
        end = (end + kStep - 1) & ~(kStep - 1);
        if (old % kStep || end >= old) return;
        rc = endAt(end);
        if (R_SUCCEEDED(rc)) {
            oldEnd_ = heapEnd;
            heapEnd = reinterpret_cast<char*>(end);
            setMallocEnd();
        }
    }
    LOG("memory: gave back %llu MB: 0x%x", static_cast<unsigned long long>((old - end) >> 20), rc);
}

SpareMemory::~SpareMemory() {
    if (!oldEnd_) return;
    Result rc = 0;
    {
        const HeapLock lock;
        rc = endAt(u64(oldEnd_));
        if (R_SUCCEEDED(rc)) heapEnd = oldEnd_, setMallocEnd();  // else HeliumNX goes on with less
    }
    LOG("memory: took it back: 0x%x", rc);
}

}  // namespace ltnx

// Every malloc, free and so on of the program comes by here (-Wl,--wrap in CMakeLists.txt).
extern "C" {
void* __real_malloc(size_t size);
void __real_free(void* p);
void* __real_realloc(void* p, size_t size);
void* __wrap_malloc(size_t size);
void __wrap_free(void* p);
void* __wrap_realloc(void* p, size_t size);

void* __wrap_malloc(size_t size) {
    void* const p = ltnx::wanted && size >= ltnx::kLarge ? ltnx::endMalloc(size) : nullptr;
    return p ? p : __real_malloc(size);
}

void __wrap_free(void* p) {
    if (ltnx::isAtEnd(p)) ltnx::freeAtEnd(p);
    else __real_free(p);
}

void* __wrap_realloc(void* p, size_t size) {
    const bool atEnd = p && ltnx::isAtEnd(p);
    if (!atEnd && !(p && ltnx::wanted && size >= ltnx::kLarge)) return p ? __real_realloc(p, size) : __wrap_malloc(size);
    const size_t had = atEnd ? ltnx::sizeAtEnd(p) : malloc_usable_size(p);
    if (atEnd && size && size <= had && size > had / 2) return p;
    if (!size) return __wrap_free(p), nullptr;
    void* const to = __wrap_malloc(size);
    if (!to) return nullptr;
    std::memcpy(to, p, std::min(had, size));
    __wrap_free(p);
    return to;
}
}
