// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <switch.h>

namespace ltnx {

// Null: not a controller of its own (the console's buttons).
inline const char* padName(HidsysUniquePadType t) {
    switch (t) {
        case HidsysUniquePadType_FullKeyController: return "Pro Controller";
        case HidsysUniquePadType_RightController: return "Joy-Con (R)";
        case HidsysUniquePadType_LeftController: return "Joy-Con (L)";
        default: return nullptr;
    }
}

}  // namespace ltnx
