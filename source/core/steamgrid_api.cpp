// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/steamgrid_api.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <ctime>

#include "core/json.hpp"

namespace ltnx {
namespace {

// The "data" array of an API answer.
yyjson_val* dataOf(const json::Doc& doc) {
    yyjson_val* root = doc.root();
    if (!yyjson_get_bool(yyjson_obj_get(root, "success"))) return nullptr;
    yyjson_val* data = yyjson_obj_get(root, "data");
    return yyjson_is_arr(data) ? data : nullptr;
}

bool isNumber(const std::string& w) { return std::all_of(w.begin(), w.end(), [](unsigned char c) { return std::isdigit(c); }); }

std::vector<std::string> numbersOf(const std::vector<std::string>& words) {
    std::vector<std::string> out;
    std::copy_if(words.begin(), words.end(), std::back_inserter(out), isNumber);
    std::sort(out.begin(), out.end());
    return out;
}

}  // namespace

std::vector<std::string> wordsOf(std::string_view text) {
    static constexpr std::string_view kRoman[] = {"i", "ii", "iii", "iv", "v", "vi", "vii", "viii", "ix", "x",
                                                  "xi", "xii", "xiii", "xiv", "xv", "xvi", "xvii", "xviii", "xix", "xx"};
    std::vector<std::string> out;
    std::string word;
    auto end = [&] {
        for (size_t i = 0; i < std::size(kRoman); ++i)
            if (word == kRoman[i]) {
                word = std::to_string(i + 1);
                break;
            }
        if (!word.empty()) out.push_back(std::move(word));
        word.clear();
    };
    for (size_t i = 0; i < text.size(); ++i) {
        const auto c = static_cast<unsigned char>(text[i]);
        if (std::isalnum(c)) word += char(std::tolower(c));
        else if (text.substr(i, 3) == "\xE2\x80\x99") i += 2;  // a curly apostrophe
        else if (text.substr(i, 3) == "\xE2\x84\xA2") end(), i += 2;  // trade mark
        else if (c == 0xC2 && i + 1 < text.size()) end(), ++i;  // registered, copyright, hard space
        else if (c >= 0x80) word += char(c);
        else if (c != '\'') end();
    }
    end();
    return out;
}

bool parseGridSearch(std::string_view json, std::vector<GridGame>& out) {
    out.clear();
    const json::Doc doc(json);
    if (!doc) return false;
    size_t i, max;
    yyjson_val* v;
    yyjson_arr_foreach(dataOf(doc), i, max, v) {
        const char* name = yyjson_get_str(yyjson_obj_get(v, "name"));
        GridGame g {yyjson_get_sint(yyjson_obj_get(v, "id")), name ? name : ""};
        if (const std::time_t released = yyjson_get_sint(yyjson_obj_get(v, "release_date")); released) {
            std::tm tm {};
            if (gmtime_r(&released, &tm)) g.year = tm.tm_year + 1900;
        }
        if (g.id > 0) out.push_back(std::move(g));
    }
    return !out.empty();
}

static std::vector<GridGame> matchWords(const std::vector<std::string>& wanted, const std::vector<GridGame>& games) {
    struct Match {
        bool ends;  // the name is the end of it: "Call of Duty: Black Ops II" before "Plutonium: Black Ops II - Zombies"
        size_t extra;
        const GridGame* game;
    };
    std::vector<Match> matches;
    const GridGame* similar = nullptr;  // "GTA V" is "Grand Theft Auto V"
    for (const auto& g : games) {
        const std::vector<std::string> words = wordsOf(g.name);
        if (numbersOf(words) != numbersOf(wanted)) continue;
        const bool all = std::all_of(wanted.begin(), wanted.end(),
                                     [&](const std::string& w) { return std::find(words.begin(), words.end(), w) != words.end(); });
        const bool ends = words.size() >= wanted.size() && std::equal(wanted.rbegin(), wanted.rend(), words.rbegin());
        if (all) matches.push_back({ends, words.size() - std::min(words.size(), wanted.size()), &g});
        else if (!similar) similar = &g;
    }
    std::stable_sort(matches.begin(), matches.end(), [](const Match& a, const Match& b) { return a.ends != b.ends ? a.ends : a.extra < b.extra; });
    std::vector<GridGame> out;
    out.reserve(matches.size() + 1);
    for (const auto& m : matches) out.push_back(*m.game);
    if (out.empty() && similar) out.push_back(*similar);
    return out;
}

std::vector<GridGame> matchGames(std::string_view name, const std::vector<GridGame>& games) {
    std::vector<std::string> wanted = wordsOf(name);
    std::vector<GridGame> out = matchWords(wanted, games);
    if (!out.empty() || wanted.size() < 2 || wanted.back().size() != 4 || !isNumber(wanted.back())) return out;
    const int year = std::atoi(wanted.back().c_str());  // no game has it in its name: then it is when it came out
    wanted.pop_back();
    out = matchWords(wanted, games);
    if (std::any_of(out.begin(), out.end(), [&](const GridGame& g) { return g.year == year; }))
        std::erase_if(out, [&](const GridGame& g) { return g.year != year; });
    return out;
}

std::vector<std::string> searchNames(std::string_view name) {
    std::vector<std::string> out {std::string(name)};
    std::string_view rest = name;
    while (out.size() < 3) {
        const size_t space = rest.find_last_of(' ');
        if (space == std::string_view::npos) break;
        const std::vector<std::string> last = wordsOf(rest.substr(space));
        if (!last.empty() && isNumber(last.back())) break;  // without its number it is another game
        rest = rest.substr(0, space);
        while (!rest.empty() && (rest.back() == ' ' || rest.back() == '-' || rest.back() == ':')) rest.remove_suffix(1);
        if (wordsOf(rest).size() < 2) break;
        out.emplace_back(rest);
    }
    return out;
}

bool parseGrids(std::string_view json, GridPicture::Kind kind, std::vector<GridPicture>& out, int& total) {
    out.clear();
    total = 0;
    const json::Doc doc(json);
    if (!doc) return false;
    yyjson_val* data = dataOf(doc);
    total = int(yyjson_get_sint(yyjson_obj_get(doc.root(), "total")));
    size_t i, max;
    yyjson_val* v;
    yyjson_arr_foreach(data, i, max, v) {
        GridPicture g;
        g.kind = kind;
        g.id = yyjson_get_sint(yyjson_obj_get(v, "id"));
        const char* url = yyjson_get_str(yyjson_obj_get(v, "url"));
        const char* thumb = yyjson_get_str(yyjson_obj_get(v, "thumb"));
        g.url = url ? url : "";
        g.thumb = thumb ? thumb : g.url;
        if (std::string_view(g.url).ends_with(".ico")) g.url = g.thumb;  // the preview is a .png of it
        g.width = int(yyjson_get_sint(yyjson_obj_get(v, "width")));
        g.height = int(yyjson_get_sint(yyjson_obj_get(v, "height")));
        if (g.id > 0 && isSteamGridUrl(g.url) && isSteamGridUrl(g.thumb)) out.push_back(std::move(g));
    }
    return data != nullptr;
}

std::string urlEncode(std::string_view text) {
    std::string out;
    for (const char ch : text) {
        const auto c = static_cast<unsigned char>(ch);
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out += ch;
            continue;
        }
        char hex[4];
        std::snprintf(hex, sizeof hex, "%%%02X", unsigned(c));
        out += hex;
    }
    return out;
}

bool isSteamGridUrl(std::string_view url) {
    constexpr std::string_view kScheme = "https://", kSite = "steamgriddb.com";
    if (!url.starts_with(kScheme) || url.find_first_of("\\ \r\n@") != std::string_view::npos) return false;
    url.remove_prefix(kScheme.size());
    const std::string_view host = url.substr(0, url.find_first_of("/?#"));
    return host == kSite || (host.size() > kSite.size() && host.ends_with(kSite) && host[host.size() - kSite.size() - 1] == '.');
}

}  // namespace ltnx
