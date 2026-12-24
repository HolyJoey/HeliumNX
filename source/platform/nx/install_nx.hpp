// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "core/nsp.hpp"

namespace ltnx {

// inUse: is this game open, or does HolyLauncher itself run in it? Called on the installer's thread.
std::unique_ptr<nsp::Sink> openInstallSink(bool toSd, std::function<bool(uint64_t)> inUse, std::string& error);

}  // namespace ltnx
