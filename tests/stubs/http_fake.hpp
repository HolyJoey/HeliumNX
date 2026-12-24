#pragma once

#include <functional>
#include <string>

#include "core/http.hpp"

namespace ltnx::http {
extern std::string fakeKey;  // the key of the request that runs
extern std::function<Response(const std::string& url, bool withKey)> fakeNet;
}
