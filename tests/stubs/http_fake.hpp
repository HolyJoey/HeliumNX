// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <functional>
#include <string>

#include "core/http.hpp"

namespace ltnx::http {
extern std::string fakeKey;  // the key of the request that runs
extern std::function<Response(const std::string& url, bool withKey)> fakeNet;
}
