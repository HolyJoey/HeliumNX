// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/album_key.hpp"

#include <array>
#include <cctype>
#include <cstdint>
#include <cstdlib>

#include "core/text.hpp"

namespace ltnx {

std::string albumButton(std::string_view ini) {
    constexpr uint64_t kAlbum = 0x010000000000100D;
    struct Entry {
        uint64_t id = 0;
        std::string key;
    };
    std::array<Entry, 8> entries;
    entries[0] = {kAlbum, "!R"};  // what Atmosphère does by itself
    bool ours = false;            // in [hbl_config]
    while (!ini.empty()) {
        const size_t end = ini.find('\n');
        const std::string line = lower(trim(ini.substr(0, end)));
        ini.remove_prefix(end == std::string_view::npos ? ini.size() : end + 1);
        if (line.empty() || line[0] == ';' || line[0] == '#') continue;
        if (line[0] == '[') {
            ours = line.starts_with("[hbl_config]");
            continue;
        }
        const size_t eq = line.find('=');
        if (!ours || eq == std::string::npos) continue;
        std::string name(trim(std::string_view(line).substr(0, eq)));
        const std::string value(trim(std::string_view(line).substr(eq + 1)));
        size_t at = 0;
        if (name.size() > 2 && name[name.size() - 2] == '_' && name.back() >= '0' && name.back() <= '7') {
            at = size_t(name.back() - '0');
            name.resize(name.size() - 2);
        }
        if (name == "program_id" || name == "title_id") entries[at].id = std::strtoull(value.c_str(), nullptr, 16);
        else if (name == "override_key") entries[at].key = value;
    }
    for (const Entry& e : entries) {
        if (e.id != kAlbum || e.key.size() < 2 || e.key[0] != '!') continue;  // without "!" the homebrew menu needs the button
        std::string button = e.key.substr(1);
        for (char& c : button) c = char(std::toupper(static_cast<unsigned char>(c)));
        return button;
    }
    return {};
}

}  // namespace ltnx
