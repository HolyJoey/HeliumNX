// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Pictures that come and go take their memory from the end of the heap, everything else from the start. Else small
// things end up behind large ones, and when the pictures are gone the system still cannot have the room back: Nintendo's
// album needs it (issue 34). On the PC this does nothing.
#pragma once

#include <cstddef>

namespace ltnx {

// For nvgCreateImage*: a picture that is dropped before the album opens.
constexpr int kImageComesAndGoes = 1 << 16;

#ifdef __SWITCH__
// While one of these lives, large pieces of memory this thread asks for come from the end.
class AtEnd {
public:
    AtEnd();
    ~AtEnd();
    AtEnd(const AtEnd&) = delete;
    AtEnd& operator=(const AtEnd&) = delete;
};

// Whole pages at the end of the heap; nullptr when there is no room. free() takes them too.
void* endMalloc(size_t size);
size_t endUsed();  // bytes
#else
struct AtEnd {
    AtEnd() {}  // not trivial: else the compiler calls it unused
};
inline size_t endUsed() { return 0; }
#endif

}  // namespace ltnx
