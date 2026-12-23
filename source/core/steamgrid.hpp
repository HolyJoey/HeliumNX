// Tile pictures from SteamGridDB. Only what the user picks is saved, in
// /config/TilesNX/pictures. The API key is the user's own, kept in
// /config/TilesNX/steamgriddb.txt. It is sent only to steamgriddb.com, never logged
// and not part of backups.
#pragma once

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace ltnx {

namespace http {
class Session;
}

struct GridGame {
    int64_t id = 0;
    std::string name;
};

struct GridPicture {
    int64_t id = 0;  // icons: negative, they are numbered apart from the grids
    std::string url, thumb;
    int width = 0, height = 0;
};

// A key in a settings file of any kind: a word of 32 hex digits on or after a name
// with "steamgrid" or "sgdb" in it. Empty if there is none.
std::string findSteamGridKey(std::string_view text);
// From /config/TilesNX/steamgriddb.txt. The first time, when that is not there, from the
// settings of CardsNX or SwitchU (read only), and then it is saved in our own file.
std::string loadSteamGridKey(const std::string& sdRoot);

bool parseGridSearch(std::string_view json, std::vector<GridGame>& out);
// The games that `name` can mean, best first. "Black Ops II" gives "Call of Duty: Black Ops II",
// never part III.
std::vector<GridGame> matchGames(std::string_view name, const std::vector<GridGame>& games);
// What to search for: the name, then without its last words ("Black Ops II Zombies").
std::vector<std::string> searchNames(std::string_view name);
// Square ones first, then icons, then posters and banners (tiles show their middle).
std::vector<GridPicture> orderPictures(const std::vector<GridPicture>& grids, const std::vector<GridPicture>& icons);
bool parseGrids(std::string_view json, std::vector<GridPicture>& out);
std::string urlEncode(std::string_view text);
// Only steamgriddb.com and its subdomains, over https.
bool isSteamGridUrl(std::string_view url);

// Does the network work on its own thread; the screen polls it.
class SteamGrid {
public:
    enum class State { Idle, Working, Ready, NoKey, Offline, BadKey, NotFound };
    struct Thumb {
        int64_t id;
        std::vector<unsigned char> data;  // JPEG or PNG; empty if it failed
    };

    SteamGrid(std::string sdRoot, std::function<void()> threadSetup) : sdRoot_(std::move(sdRoot)), setup_(std::move(threadSetup)) {}
    ~SteamGrid();
    SteamGrid(const SteamGrid&) = delete;
    SteamGrid& operator=(const SteamGrid&) = delete;

    void search(const std::string& name);  // drops whatever was still going on
    void cancel();
    State state();
    std::vector<GridPicture> pictures();
    std::string gameName();  // whose pictures they are
    std::vector<Thumb> takeThumbs();  // those that arrived since the last call
    // Fetches one picture in full and saves it. finished() returns its file name once.
    void download(const GridPicture& picture);
    bool finished(std::string& fileName, bool& ok);
    bool busy();

private:
    struct Job {
        std::string name;
        GridPicture picture;  // set: a download
        bool isDownload = false;
        int generation = 0;
    };
    void push(Job job);
    void work();
    void runSearch(const Job& job);
    void runDownload(const Job& job);
    void loadThumbs(int generation, http::Session& net);  // those still missing
    bool stale(int generation);
    void setState(int generation, State s);

    std::string sdRoot_;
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
    size_t nextThumb_ = 0;  // worker thread only
    std::vector<Thumb> thumbs_;
    bool done_ = false, doneOk_ = false;
    std::string doneName_;
};

}  // namespace ltnx
