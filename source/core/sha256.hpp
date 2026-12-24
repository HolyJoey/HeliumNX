// SHA-256, to check a download.
#pragma once

#include <cstddef>
#include <string>

namespace ltnx {

std::string sha256Hex(const void* data, size_t size);  // 64 lowercase digits

}  // namespace ltnx
