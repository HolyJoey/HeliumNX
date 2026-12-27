// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// The network of the tests and of a PC build without libcurl: offline, unless a test sets fakeNet.
#include "http_fake.hpp"

#include <algorithm>

namespace ltnx::http {
std::function<Response(const std::string& url, bool withKey)> fakeNet;
std::string fakeKey;
std::string noAnswer(const std::string& otherwise) { return otherwise; }
struct Session::Impl {};
Session::Session() = default;
Session::~Session() = default;
Response Session::get(const std::string& url, const std::string& bearer, size_t, const std::atomic<int>&, int, const std::atomic<bool>&) {
    fakeKey = bearer;
    return fakeNet ? fakeNet(url, !bearer.empty()) : Response {};
}
Response Session::download(const std::string& url, uint64_t maxSize, const Sink& to, const std::atomic<int>&, int, const std::atomic<bool>&) {
    Response r = fakeNet ? fakeNet(url, false) : Response {};
    if (r.status != 200) return r;
    if (r.body.size() > maxSize) return {};
    for (size_t at = 0; at < r.body.size(); at += 1000)  // in pieces, as it really comes
        if (!to(r.body.data() + at, std::min<size_t>(1000, r.body.size() - at))) return {};
    r.body.clear();
    return r;
}
}  // namespace ltnx::http
