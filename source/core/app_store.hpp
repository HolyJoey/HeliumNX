// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// The HB App Store: which homebrew on the card it has a newer version of, and the packages with them.
#pragma once

#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "core/catalog.hpp"
#include "core/zip.hpp"

namespace ltnx {

struct AppUpdate {
    std::string path, name, version;  // the homebrew on the card, and the version in the store
    std::string package, md5, file;   // the store's package, its checksum, and the app in it
};
// The homebrew in `apps` that the store's list has a newer version of, by name. `installed` is what
// the store itself noted when it installed something: package name to version.
bool parseStore(std::string_view json, const std::vector<AppEntry>& apps, const std::map<std::string, std::string>& installed,
                std::vector<AppUpdate>& out);
bool isPackageName(std::string_view s);  // can be a part of a web address, and lead nowhere else

// Finds the app of `u` in its package.
enum class Package {
    Ok,
    Damaged,
    MoreFiles,   // for elsewhere on the card too
    Older,       // than the one on the card, whatever the store calls it
    NotReplaced  // it is fine, but the card did not take it
};
Package findApp(const Zip& package, const AppUpdate& u, ZipFile& app);

}  // namespace ltnx
