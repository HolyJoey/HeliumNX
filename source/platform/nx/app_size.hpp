// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// How much room a game takes, per storage. ns has to be open.
#pragma once

#include <switch.h>

#include <cstring>

#include "platform/console.hpp"

namespace ltnx {

inline bool readAppSize(u64 id, AppSize& out) {
    struct Entry {  // what nsCalculateApplicationOccupiedSize fills in, once per storage
        u8 storage;
        u8 pad[7];
        u64 app, patch, addOn;
    } entries[4];
    static_assert(sizeof entries == sizeof(NsApplicationOccupiedSize));
    NsApplicationOccupiedSize raw {};
    if (R_FAILED(nsCalculateApplicationOccupiedSize(id, &raw))) return false;
    std::memcpy(entries, &raw, sizeof entries);
    for (const Entry& e : entries) {
        const u64 all = e.app + e.patch + e.addOn;
        if (e.storage == NcmStorageId_BuiltInUser) out.console += all;
        if (e.storage == NcmStorageId_SdCard) out.sd += all;
    }
    return true;
}

}  // namespace ltnx
