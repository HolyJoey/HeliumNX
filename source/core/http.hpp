// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// HTTPS GET with libcurl, certificates checked. Call from a worker thread.
#pragma once

#include <atomic>
#include <cstdint>
#include <ctime>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace ltnx::http {

struct Response {
    long status = 0;  // 0: no answer (offline, bad certificate, cancelled, too big)
    std::vector<unsigned char> body;
    std::string location {};  // where a redirect points
    std::string_view text() const { return {reinterpret_cast<const char*>(body.data()), body.size()}; }
};

// What to say when there was no answer. A clock that is wrong makes every site's certificate look invalid.
std::string noAnswer(const std::string& otherwise);
std::string noAnswerText(bool certificateRefused, std::time_t now, const std::string& otherwise);

// Keeps the connection open between requests, so many small files go quickly.
class Session {
public:
    Session();
    ~Session();
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
    // bearer: sent as the Authorization header when not empty. Redirects are never followed.
    Response get(const std::string& url, const std::string& bearer, size_t maxSize, const std::atomic<int>& generation, int expected,
                 const std::atomic<bool>& stop);
    // For large files: what a 200 answer holds goes to `to` in pieces and never into memory as a whole;
    // the body of the Response stays empty. When `to` returns false the transfer ends, with status 0.
    using Sink = std::function<bool(const void* data, size_t size)>;
    Response download(const std::string& url, uint64_t maxSize, const Sink& to, const std::atomic<int>& generation, int expected,
                      const std::atomic<bool>& stop);
    // For the requests from here on: the longest one may take (40), and where to count the bytes
    // that came in and how many there will be.
    void allowSeconds(long seconds) { seconds_ = seconds; }
    void reportTo(std::atomic<uint64_t>* got, std::atomic<uint64_t>* total = nullptr) { got_ = got, total_ = total; }

private:
    Response transfer(const std::string& url, const std::string& bearer, uint64_t maxSize, const Sink* to, const std::atomic<int>& generation,
                      int expected, const std::atomic<bool>& stop);
    long seconds_ = 40;
    std::atomic<uint64_t>* got_ = nullptr;
    std::atomic<uint64_t>* total_ = nullptr;
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace ltnx::http
