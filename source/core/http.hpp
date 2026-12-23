// HTTPS GET with libcurl, certificates checked. Call from a worker thread.
#pragma once

#include <atomic>
#include <memory>
#include <string>
#include <vector>

namespace ltnx::http {

struct Response {
    long status = 0;  // 0: no answer (offline, bad certificate, cancelled, too big)
    std::vector<unsigned char> body;
};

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

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace ltnx::http
