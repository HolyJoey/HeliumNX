// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// What is at a real path (with the SD card's root in front). Only looks: writing goes through fs.hpp.
#pragma once

#include <sys/stat.h>

#include <string>

namespace ltnx {

inline bool isDir(const std::string& realPath) {
    struct stat st {};
    return stat(realPath.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}
inline bool isFile(const std::string& realPath) {
    struct stat st {};
    return stat(realPath.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

}  // namespace ltnx
