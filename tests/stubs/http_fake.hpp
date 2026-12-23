#pragma once

#include <functional>

#include "core/http.hpp"

namespace ltnx::http {
extern std::function<Response(const std::string& url, bool withKey)> fakeNet;
}
