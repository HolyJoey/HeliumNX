// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// What SteamGridDB answers, and finding the right game in it.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace ltnx {

struct GridGame {
    int64_t id = 0;
    std::string name;
    int year = 0;  // of its release; 0 = not known
};

struct GridPicture {
    enum class Kind { Grid, Icon, Hero, Logo };
    int64_t id = 0;  // each kind has its own numbers
    Kind kind = Kind::Grid;
    std::string game;
    int64_t key() const { return id * 4 + int(kind); }
    std::string url, thumb;
    int width = 0, height = 0;
};

// Its words, small, with Roman numbers up to 20 as digits: II and 2 are the same.
std::vector<std::string> wordsOf(std::string_view text);
bool parseGridSearch(std::string_view json, std::vector<GridGame>& out);
// The games that `name` can mean, best first. "Black Ops II" gives "Call of Duty: Black Ops II",
// never part III. A year at the end tells games of the same name apart: "Most Wanted 2005".
std::vector<GridGame> matchGames(std::string_view name, const std::vector<GridGame>& games);
// What to search for: the name, then without its last words ("Black Ops II Zombies").
std::vector<std::string> searchNames(std::string_view name);
// total: how many there are on all pages.
bool parseGrids(std::string_view json, GridPicture::Kind kind, std::vector<GridPicture>& out, int& total);
std::string urlEncode(std::string_view text);
// Only steamgriddb.com and its subdomains, over https.
bool isSteamGridUrl(std::string_view url);

}  // namespace ltnx
