// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/release.hpp"

#include <monocypher-ed25519.h>

#include <algorithm>
#include <optional>

#include "core/json.hpp"
#include "core/text.hpp"
#include "core/versions.hpp"

namespace ltnx {
using json::str;

const ReleaseKey kReleaseKey {
    0x1e, 0x57, 0xe5, 0xef, 0xbb, 0xbb, 0x58, 0x0c, 0x46, 0xce, 0xe3, 0x72, 0x2c, 0x6d, 0xa8, 0x31,
    0x82, 0x11, 0x5f, 0x9a, 0xb2, 0x95, 0x5b, 0x98, 0x55, 0x4e, 0x35, 0x38, 0xb1, 0xc1, 0xfe, 0x6c};

namespace {

constexpr size_t kMostNotes = 6000;

struct Link {
    size_t words, end;  // where the "]" after its words is, and the ")" after its address
};
// The link that starts with the "[" at `at`. Its address can have brackets of its own, in pairs.
std::optional<Link> linkAt(std::string_view line, size_t at) {
    const size_t words = line.find_first_of("[]", at + 1);
    if (words == std::string_view::npos || line.substr(words, 2) != "](") return {};
    int open = 0;
    for (size_t i = words + 1; i < line.size(); ++i) {
        if (line[i] == '(') ++open;
        else if (line[i] == ')' && --open == 0) return Link {words, i};
    }
    return {};
}

// One line without the marks for bold, code and links.
std::string plainLine(std::string_view line) {
    std::string out;
    std::optional<Link> link;  // the one whose words these are
    for (size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (link && i == link->words) {
            i = link->end;
            link.reset();
            continue;
        }
        if (c == '[' && !link) {
            link = linkAt(line, i);
            if (link) continue;
        }
        if (c != '`' && line.substr(i, 2) != "**" && (c != '*' || i == 0 || line[i - 1] != '*')) {
            out += static_cast<unsigned char>(c) < 0x20 ? ' ' : c;
        }
    }
    return out;
}

// No more than `most` bytes, and not in the middle of a letter.
void cutText(std::string& s, size_t most) {
    if (s.size() <= most) return;
    while (most > 0 && (static_cast<unsigned char>(s[most]) & 0xC0) == 0x80) --most;
    s.resize(most);
}

}  // namespace

std::string releaseNotes(std::string_view md) {
    std::string out;
    while (!md.empty() && out.size() < kMostNotes) {
        const size_t end = std::min(md.find('\n'), md.size());
        std::string_view line = trim(md.substr(0, end));
        md.remove_prefix(std::min(end + 1, md.size()));
        std::string_view mark;
        if (line.starts_with('#')) {
            mark = "# ";
            line = trim(line.substr(std::min(line.find_first_not_of('#'), line.size())));
            if (lower(line) == "install") break;
        } else if (line.starts_with("- ") || line.starts_with("* ")) {
            mark = "- ";
            line = trim(line.substr(2));
        }
        if (line.starts_with("![") || line.starts_with('<')) continue;
        const std::string text = plainLine(line);
        if (text.empty()) continue;
        if (!out.empty()) out += '\n';
        out.append(mark).append(text);
    }
    cutText(out, kMostNotes);
    return out;
}

bool isGitHubFile(std::string_view url) {
    for (const std::string_view start : {"https://github.com/HolyJoey/HeliumNX/releases/download/", "https://release-assets.githubusercontent.com/",
                                         "https://objects.githubusercontent.com/"})
        if (url.starts_with(start)) return true;
    return false;
}

bool isUsable(const LauncherRelease& r) {
    return isVersion(r.version) && r.version.size() <= 24 && isGitHubFile(r.url) && r.sha256.size() == 64 && r.size > 0 && r.size <= kMaxNro &&
           (r.signature.empty() || isGitHubFile(r.signature));
}

bool parseRelease(std::string_view json, LauncherRelease& out) {
    const json::Doc doc(json);
    LauncherRelease r;
    r.version = str(doc.root(), "tag_name");
    if (r.version.starts_with('v') || r.version.starts_with('V')) r.version.erase(0, 1);
    size_t i = 0, n = 0;
    yyjson_val* a = nullptr;
    yyjson_arr_foreach(yyjson_obj_get(doc.root(), "assets"), i, n, a) {
        const std::string name = str(a, "name"), url = str(a, "browser_download_url");
        if (name == "HeliumNX.nro.sig") r.signature = url;
        if (name != "HeliumNX.nro") continue;
        r.url = url;
        r.size = yyjson_get_uint(yyjson_obj_get(a, "size"));
        if (const std::string digest = str(a, "digest"); digest.starts_with("sha256:")) r.sha256 = lower(std::string_view(digest).substr(7));
    }
    if (!isUsable(r)) return false;
    r.notes = releaseNotes(str(doc.root(), "body"));
    out = std::move(r);
    return true;
}

std::string signedText(const LauncherRelease& r) { return "HeliumNX " + r.version + "\n" + r.sha256 + "\n"; }

bool isSignedBy(const ReleaseKey& key, const LauncherRelease& r, std::string_view signature) {
    std::array<uint8_t, 64> s {};
    if (!fromHex(trim(signature), s.data(), s.size())) return false;
    const std::string text = signedText(r);
    return crypto_ed25519_check(s.data(), key.data(), reinterpret_cast<const uint8_t*>(text.data()), text.size()) == 0;
}

}  // namespace ltnx
