// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// A release of HeliumNX on GitHub: what it says about itself, and who made it.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace ltnx {

constexpr size_t kMaxNro = 96 * size_t(1024) * 1024;  // no app that is downloaded is larger

struct LauncherRelease {
    std::string version, url, sha256;
    uint64_t size = 0;
    std::string notes;          // what is new, by releaseNotes()
    std::string signature {};  // where its signature is; empty if it has none
};
// The text of a release as plain lines: "# " starts a heading, "- " a point. Without links, pictures
// and other marks, and without what comes from the heading "Install" on.
std::string releaseNotes(std::string_view markdown);
// The answer of GitHub's releases/latest. False if it holds no HeliumNX.nro with a checksum.
bool parseRelease(std::string_view json, LauncherRelease& out);
bool isGitHubFile(std::string_view url);  // of HeliumNX's releases, or where GitHub sends on to
bool isUsable(const LauncherRelease& r);

// Each release is signed with a key that is only on its maker's computer (tools/sign_release.sh). So
// somebody who gets into the GitHub account still cannot give out another HeliumNX.
using ReleaseKey = std::array<uint8_t, 32>;  // Ed25519, the public half
extern const ReleaseKey kReleaseKey;
// What is signed: the version and the checksum, so an old file cannot pass as a new one.
std::string signedText(const LauncherRelease& r);
// `signature`: what is in HeliumNX.nro.sig, 128 hex digits.
bool isSignedBy(const ReleaseKey& key, const LauncherRelease& r, std::string_view signature);

}  // namespace ltnx
