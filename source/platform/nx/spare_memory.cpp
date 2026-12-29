// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "platform/nx/spare_memory.hpp"

#include <unistd.h>

#include "core/log.hpp"

extern "C" char* fake_heap_end;  // libnx: malloc never goes past it

namespace ltnx {
namespace {

constexpr u64 kStep = 0x200000;       // the heap grows and shrinks by 2 MB
constexpr u64 kKept = 16 * 0x100000;  // room HeliumNX keeps to work with

// The heap ends here from now on.
Result endAt(const char* end) {
    u64 start = 0;
    void* at = nullptr;
    const Result rc = svcGetInfo(&start, InfoType_HeapRegionAddress, CUR_PROCESS_HANDLE, 0);
    return R_FAILED(rc) ? rc : svcSetHeapSize(&at, u64(end) - start);
}

}  // namespace

SpareMemory::SpareMemory() {
    char* const old = fake_heap_end;
    const u64 used = u64(sbrk(0));  // above this nothing was ever handed out
    const u64 end = (used + kKept + kStep - 1) & ~(kStep - 1);
    if (u64(old) % kStep || end >= u64(old)) return;
    fake_heap_end = reinterpret_cast<char*>(end);  // first: another thread may ask for memory right now
    const Result rc = endAt(fake_heap_end);
    if (R_FAILED(rc)) fake_heap_end = old;
    else oldEnd_ = old;
    LOG("memory: gave back %llu MB: 0x%x", static_cast<unsigned long long>((u64(old) - end) >> 20), rc);
}

SpareMemory::~SpareMemory() {
    if (!oldEnd_) return;
    const Result rc = endAt(oldEnd_);
    if (R_SUCCEEDED(rc)) fake_heap_end = oldEnd_;  // else HeliumNX goes on with less
    LOG("memory: took it back: 0x%x", rc);
}

}  // namespace ltnx
