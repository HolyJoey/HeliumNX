// HTTPS GET with libcurl, certificates checked. Call from a worker thread.
#pragma once

#include <atomic>
#include <string>
#include <vector>

namespace ltnx::http {

struct Response {
    long status = 0;  // 0: no answer (offline, bad certificate, cancelled, too big)
    std::vector<unsigned char> body;
};

// bearer: sent as the Authorization header when not empty; redirects are then not followed.
Response get(const std::string& url, const std::string& bearer, size_t maxSize, const std::atomic<int>& generation, int expected,
             const std::atomic<bool>& stop);

}  // namespace ltnx::http
