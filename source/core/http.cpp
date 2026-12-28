// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/http.hpp"

#include <curl/curl.h>

#include <algorithm>
#include <mutex>

#ifdef __SWITCH__
#include <switch.h>
#endif

#include "core/clock.hpp"
#include "core/log.hpp"

namespace ltnx::http {
namespace {

std::atomic<int> refusedAt {-1};  // clockJumps() when the last answer was refused for its certificate; -1: it was not

struct Transfer {
    CURL* curl;
    Response response;
    uint64_t maxSize;
    const Session::Sink* to;  // null: into the response
    const std::atomic<int>& generation;
    int expected;
    const std::atomic<bool>& stop;
    std::atomic<uint64_t>* got;
    std::atomic<uint64_t>* total;
    uint64_t size = 0;
};

size_t onData(const char* data, size_t size, size_t count, void* user) {
    auto& t = *static_cast<Transfer*>(user);
    const size_t n = size * count;
    if (t.size + n > t.maxSize) return 0;  // ends the transfer
    if (t.to) {
        long status = 0;
        curl_easy_getinfo(t.curl, CURLINFO_RESPONSE_CODE, &status);
        if (status != 200) return n;  // the text of a redirect or a mistake
        if (!(*t.to)(data, n)) return 0;
    } else {
        auto& body = t.response.body;
        curl_off_t all = 0;  // at once: growing step by step needs up to three times as much for a moment
        if (body.empty() && curl_easy_getinfo(t.curl, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &all) == CURLE_OK && all > 0)
            body.reserve(size_t(std::min(uint64_t(all), uint64_t(t.maxSize))));
        body.insert(body.end(), data, data + n);
    }
    t.size += n;
    if (t.got) *t.got = t.size;
    return n;
}

int onProgress(void* user, curl_off_t total, curl_off_t, curl_off_t, curl_off_t) {
    const auto& t = *static_cast<const Transfer*>(user);
    if (t.total && total > 0) *t.total = uint64_t(total);
    return t.stop || t.generation != t.expected ? 1 : 0;
}

// The network is open for as long as a session lives. The sockets are shared: sessions can overlap.
class Network {
public:
    Network() {
        const std::lock_guard lock(mutex_);
        if (users_++ > 0) return;
        ok_ = true;
#ifdef __SWITCH__
        ok_ = R_SUCCEEDED(socketInitializeDefault());
        if (!ok_) LOG("http: no sockets");
#endif
        ok_ = ok_ && curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK;
    }
    ~Network() {
        const std::lock_guard lock(mutex_);
        if (--users_ > 0) return;
        curl_global_cleanup();
#ifdef __SWITCH__
        socketExit();
#endif
    }
    Network(const Network&) = delete;
    Network& operator=(const Network&) = delete;
    static bool ok() {
        const std::lock_guard lock(mutex_);
        return ok_;
    }

private:
    static inline std::mutex mutex_;
    static inline int users_ = 0;
    static inline bool ok_ = true;
};

}  // namespace

std::string noAnswer(const std::string& otherwise) { return noAnswerText(refusedAt == clockJumps(), std::time(nullptr), otherwise); }

struct Session::Impl {
    Network network;
    CURL* curl = network.ok() ? curl_easy_init() : nullptr;
    ~Impl() {
        if (curl) curl_easy_cleanup(curl);
    }
    Impl() = default;
    Impl(const Impl&) = delete;
    Impl& operator=(const Impl&) = delete;
};

Session::Session() : impl_(std::make_unique<Impl>()) {}
Session::~Session() = default;

Response Session::get(const std::string& url, const std::string& bearer, size_t maxSize, const std::atomic<int>& generation, int expected,
                      const std::atomic<bool>& stop) {
    return transfer(url, bearer, maxSize, nullptr, generation, expected, stop);
}

Response Session::download(const std::string& url, uint64_t maxSize, const Sink& to, const std::atomic<int>& generation, int expected,
                           const std::atomic<bool>& stop) {
    return transfer(url, "", maxSize, &to, generation, expected, stop);
}

Response Session::transfer(const std::string& url, const std::string& bearer, uint64_t maxSize, const Sink* to, const std::atomic<int>& generation,
                           int expected, const std::atomic<bool>& stop) {
    CURL* curl = impl_->curl;
    if (!curl) return {};
    curl_easy_reset(curl);  // forgets the options and the key, keeps the connection
    Transfer t {curl, {}, maxSize, to, generation, expected, stop, got_, total_};
    curl_slist* headers = nullptr;
    if (!bearer.empty()) headers = curl_slist_append(headers, ("Authorization: Bearer " + bearer).c_str());
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "HeliumNX");
#if LIBCURL_VERSION_NUM >= 0x075500
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "https");
#else  // devkitPro has 7.69
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS, long(CURLPROTO_HTTPS));
#endif
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 8L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, seconds_);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 200L);  // no answer for 20 s: give up
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 20L);
    curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "");  // compressed, whatever this curl can
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, onData);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &t);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, onProgress);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &t);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    CURLcode rc = curl_easy_perform(curl);
    // The console may have got the right time after HeliumNX started.
    if (rc == CURLE_PEER_FAILED_VERIFICATION && rereadClock()) {
        LOG("http: the clock was changed, once more");
        rc = curl_easy_perform(curl);
    }
    if (rc == CURLE_OK || rc == CURLE_PEER_FAILED_VERIFICATION) refusedAt = rc != CURLE_OK ? clockJumps().load() : -1;
    if (rc == CURLE_OK) {
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &t.response.status);
        const char* next = nullptr;
        if (curl_easy_getinfo(curl, CURLINFO_REDIRECT_URL, &next) == CURLE_OK && next) t.response.location = next;
    }
    else if (!stop && generation == expected) {
        const size_t from = url.find("://"), host = from == std::string::npos ? 0 : from + 3;
        LOG("http: %s: %s", url.substr(host, url.find_first_of("/?", host) - host).c_str(), curl_easy_strerror(rc));  // only the server
    }
    if (rc != CURLE_OK) t.response = {};
    curl_easy_reset(curl);
    curl_slist_free_all(headers);
    return std::move(t.response);
}

}  // namespace ltnx::http
