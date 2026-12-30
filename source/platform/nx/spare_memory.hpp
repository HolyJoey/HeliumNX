// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// The HOME menu and Nintendo's own screens share one part of the memory. HeliumNX reserves more of it than it
// uses: while one of these lives, the system has the rest back.
#pragma once

#include <switch.h>

namespace ltnx {

// Writes down what keeps the memory: the pieces in use at its end and the largest ones. Never what is in them.
void logHeap();

class SpareMemory {
public:
    SpareMemory();
    ~SpareMemory();
    SpareMemory(const SpareMemory&) = delete;
    SpareMemory& operator=(const SpareMemory&) = delete;

private:
    char* oldEnd_ = nullptr;  // null: nothing was given back
};

}  // namespace ltnx
