// The network of the tests and of a PC build without libcurl: always offline.
#include "core/http.hpp"

namespace ltnx::http {
Response get(const std::string&, const std::string&, size_t, const std::atomic<int>&, int, const std::atomic<bool>&) { return {}; }
}  // namespace ltnx::http
