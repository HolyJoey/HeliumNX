// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// The network of the tests and of a PC build without libcurl: offline, unless a test sets fakeNet.
#include "http_fake.hpp"

namespace ltnx::http {
std::function<Response(const std::string& url, bool withKey)> fakeNet;
std::string fakeKey;
struct Session::Impl {};
Session::Session() = default;
Session::~Session() = default;
Response Session::get(const std::string& url, const std::string& bearer, size_t, const std::atomic<int>&, int, const std::atomic<bool>&) {
    fakeKey = bearer;
    return fakeNet ? fakeNet(url, !bearer.empty()) : Response {};
}
}  // namespace ltnx::http
