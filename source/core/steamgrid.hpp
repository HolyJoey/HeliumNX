// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Pictures to choose from on SteamGridDB. Only what the user picks is saved, in
// /config/HolyLauncher/pictures. The API key is the user's own, kept in
// /config/HolyLauncher/steamgriddb.txt. It is sent only to steamgriddb.com, never logged
// and not part of backups.
#pragma once

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "gfx/pixels.hpp"

namespace ltnx {

namespace http {
class Session;
}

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

// A key in a settings file of any kind: a word of 32 hex digits on or after a name
// with "steamgrid" or "sgdb" in it. Empty if there is none.
std::string findSteamGridKey(std::string_view text);
// What a person typed or pasted as their key, without the spaces around it. Empty if it is not one.
std::string cleanSteamGridKey(std::string_view text);
bool saveSteamGridKey(const std::string& key);
// From /config/HolyLauncher/steamgriddb.txt. The first time, when that is not there, from the
// settings of CardsNX or SwitchU (read only), and then it is saved in our own file.
std::string loadSteamGridKey(const std::string& sdRoot);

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

// Does the network work on its own thread; the screen polls it.
class SteamGrid {
public:
    enum class State { Idle, Working, Ready, NoKey, Offline, BadKey, NotFound };
    struct Thumb {
        int64_t key;
        std::vector<unsigned char> data;  // JPEG or PNG; empty if it failed
    };

    SteamGrid(std::string sdRoot, std::function<void()> threadSetup) : sdRoot_(std::move(sdRoot)), setup_(std::move(threadSetup)) {}
    ~SteamGrid();
    SteamGrid(const SteamGrid&) = delete;
    SteamGrid& operator=(const SteamGrid&) = delete;

    // Everything, or only what fits one use. What is picked for a use is saved at the size it is shown in.
    enum class Use { Any, Icon, Cover, Background, Logo };
    // Drops whatever was still going on. game: the one the user picked, else the best match counts.
    void search(const std::string& name, Use use = Use::Any, const GridGame& game = {});
    void cancel();
    State state();
    std::vector<GridPicture> pictures();  // grows while more are found
    size_t pictureCount();
    std::string gameName();  // whose pictures they are
    // Every game that was found for the name, best match first.
    std::vector<GridGame> games();
    size_t gameCount();
    // The previews to load now, first ones first. Each comes once, until it is forgotten.
    void want(std::vector<GridPicture> pictures);
    void forget(int64_t key);
    std::vector<Thumb> takeThumbs();  // those that arrived since the last call
    // Fetches one picture in full and saves it. finished() returns its file name once.
    void download(const GridPicture& picture);
    bool finished(std::string& fileName, bool& ok);
    // Reads a whole picture into memory, to pick a part of it: from SteamGridDB (when it has a url), else
    // or when that fails the file on the SD card. True from takeSource() once it is done.
    void openSource(const GridPicture& picture, const std::string& path);
    bool takeSource(Pixels& out, bool& whole);  // whole: it is the one from SteamGridDB
    bool busy();

private:
    struct Job {
        std::string name;
        GridPicture picture;  // set: a download
        bool isDownload = false;
        bool isSource = false;  // not saved but kept for takeSource()
        std::string path;
        GridGame game;
        Use use = Use::Any;
        int generation = 0;
    };
    struct Step {  // one request for a list of pictures
        std::string path, game;
        GridPicture::Kind kind;
        int page = 0;
        int generation = 0;
    };
    void push(Job job);
    void work();
    void runSearch(const Job& job, http::Session& net);
    void runStep(Step step, http::Session& net);
    void runDownload(const Job& job, http::Session& net);
    void runSource(const Job& job, http::Session& net);
    void loadThumb(const GridPicture& picture, int generation, http::Session& net);
    const GridPicture* nextWanted() const;  // with the mutex held
    bool stale(int generation);
    void setState(int generation, State s);

    std::string sdRoot_;
    Use use_ = Use::Any;  // main thread only
    std::function<void()> setup_;
    std::thread worker_;
    std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<Job> jobs_;
    std::atomic<bool> stop_ {false};
    std::atomic<int> generation_ {0};
    bool working_ = false;
    State state_ = State::Idle;
    std::vector<GridPicture> pictures_;
    std::string gameName_;
    std::vector<GridGame> games_;
    Pixels source_;
    bool sourceDone_ = false, sourceWhole_ = false;
    std::deque<Step> steps_;
    std::vector<GridPicture> wanted_;
    std::set<int64_t> loaded_;
    std::string key_;       // worker thread only
    bool offline_ = false;  // worker thread only
    std::vector<Thumb> thumbs_;
    bool done_ = false, doneOk_ = false;
    std::string doneName_;
};

}  // namespace ltnx
