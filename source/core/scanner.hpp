// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Finds /switch/*.nro and /switch/*/*.nro. Read-only.
#pragma once

#include <string>
#include <unordered_map>
#include <vector>

#include "core/catalog.hpp"

namespace ltnx {

// sdRoot is Platform::sdRoot(). Skips HolyLauncher's own folder.
// An NRO whose path, size and modified time match `cache` is not read again.
using NroCache = std::unordered_map<std::string, NroItem>;
std::vector<NroItem> scanNros(const std::string& sdRoot, const NroCache* cache = nullptr);

}  // namespace ltnx
