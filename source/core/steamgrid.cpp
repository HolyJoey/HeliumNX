// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/steamgrid.hpp"

#include <dirent.h>
#include <sys/stat.h>
#include <yyjson.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <ctime>

#include "core/art.hpp"
#include "core/fs.hpp"
#include "core/http.hpp"
#include "core/log.hpp"
#include "core/looks.hpp"
#include "gfx/pixels.hpp"

namespace ltnx {
namespace {

constexpr const char* kApi = "https://www.steamgriddb.com/api/v2/";
constexpr size_t kMaxPicture = 20 * 1024 * 1024;
constexpr size_t kMaxResults = 1000;
constexpr size_t kMaxGames = 5;  // the game, then its other editions
constexpr int kPageSize = 50, kMaxPages = 8;

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = char(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

// A word of exactly 32 hex digits that starts at or after `from` and before `to`.
std::string hexWord(std::string_view text, size_t from, size_t to) {
    to = std::min(to, text.size());
    size_t run = 0;
    for (size_t i = from; i <= to; ++i) {
        const bool hex = i < to && std::isxdigit(static_cast<unsigned char>(text[i]));
        if (hex) {
            ++run;
            continue;
        }
        const bool word = i < to && std::isalnum(static_cast<unsigned char>(text[i]));
        const bool before = i > run && std::isalnum(static_cast<unsigned char>(text[i - run - 1]));
        if (run == 32 && !word && !before) return std::string(text.substr(i - 32, 32));
        run = 0;
    }
    return {};
}

bool isSettingsFile(const std::string& name) {
    const std::string l = lower(name);
    static constexpr std::string_view kEndings[] = {".json", ".ini", ".cfg", ".conf", ".toml", ".txt"};
    return std::any_of(std::begin(kEndings), std::end(kEndings), [&](std::string_view ext) { return l.size() > ext.size() && l.ends_with(ext); });
}

std::string keyInFolder(const std::string& sdRoot, const std::string& folder, int depth) {
    std::vector<std::string> folders;
    std::string found;
    DIR* d = opendir((sdRoot + folder).c_str());
    if (!d) return {};
    while (const dirent* e = readdir(d)) {
        const std::string name = e->d_name;
        if (name == "." || name == "..") continue;
        std::string path = folder;
        path.append("/").append(name);
        struct stat st {};
        if (stat((sdRoot + path).c_str(), &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) {
            folders.push_back(path);
            continue;
        }
        std::string text;
        if (isSettingsFile(name) && fs::readFile(path, text, 1024 * 1024)) found = findSteamGridKey(text);
        if (!found.empty()) break;
    }
    closedir(d);
    for (const auto& f : folders) {
        if (!found.empty() || depth <= 0) break;
        found = keyInFolder(sdRoot, f, depth - 1);
    }
    return found;
}

// The "data" array of an API answer. The caller frees doc.
yyjson_val* dataOf(yyjson_doc* doc) {
    yyjson_val* root = yyjson_doc_get_root(doc);
    if (!yyjson_get_bool(yyjson_obj_get(root, "success"))) return nullptr;
    yyjson_val* data = yyjson_obj_get(root, "data");
    return yyjson_is_arr(data) ? data : nullptr;
}

std::string_view textOf(const http::Response& r) { return {reinterpret_cast<const char*>(r.body.data()), r.body.size()}; }

bool isPng(const std::vector<unsigned char>& d) { return d.size() > 8 && d[0] == 0x89 && d[1] == 'P' && d[2] == 'N' && d[3] == 'G'; }
bool isJpeg(const std::vector<unsigned char>& d) { return d.size() > 3 && d[0] == 0xFF && d[1] == 0xD8 && d[2] == 0xFF; }

// Lower case words; Roman numbers up to 20 as digits, so that II and 2 are the same.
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

bool isNumber(const std::string& w) { return std::all_of(w.begin(), w.end(), [](unsigned char c) { return std::isdigit(c); }); }

std::vector<std::string> numbersOf(const std::vector<std::string>& words) {
    std::vector<std::string> out;
    std::copy_if(words.begin(), words.end(), std::back_inserter(out), isNumber);
    std::sort(out.begin(), out.end());
    return out;
}

}  // namespace

std::string findSteamGridKey(std::string_view text) {
    const std::string l = lower(text);
    for (std::string_view name : {"steamgrid", "steam_grid", "steam-grid", "sgdb"}) {
        for (size_t at = l.find(name); at != std::string::npos; at = l.find(name, at + 1))
            if (std::string key = hexWord(text, at, at + 160); !key.empty()) return key;
    }
    return {};
}

std::string cleanSteamGridKey(std::string_view text) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) text.remove_prefix(1);
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) text.remove_suffix(1);
    return text.size() == 32 ? hexWord(text, 0, text.size()) : std::string();
}

bool saveSteamGridKey(const std::string& key) {
    return !key.empty() && fs::makeDirs("/config/HolyLauncher") && fs::writeFileAtomic("/config/HolyLauncher/steamgriddb.txt", key + "\n");
}

std::string loadSteamGridKey(const std::string& sdRoot) {
    std::string text;
    if (fs::readFile("/config/HolyLauncher/steamgriddb.txt", text, 4096))
        if (std::string key = hexWord(text, 0, text.size()); !key.empty()) return key;
    for (const char* folder : {"/config/CardsNX", "/switch/CardsNX", "/config/SwitchU"})
        if (std::string key = keyInFolder(sdRoot, folder, 2); !key.empty()) {
            if (!saveSteamGridKey(key))
                LOG("steamgrid: could not save the key in our own file");
            return key;
        }
    return {};
}

bool parseGridSearch(std::string_view json, std::vector<GridGame>& out) {
    out.clear();
    yyjson_doc* doc = yyjson_read(json.data(), json.size(), 0);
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
    yyjson_doc_free(doc);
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
    yyjson_doc* doc = yyjson_read(json.data(), json.size(), 0);
    if (!doc) return false;
    yyjson_val* data = dataOf(doc);
    total = int(yyjson_get_sint(yyjson_obj_get(yyjson_doc_get_root(doc), "total")));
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
    const bool ok = data != nullptr;
    yyjson_doc_free(doc);
    return ok;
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

SteamGrid::~SteamGrid() {
    {
        const std::lock_guard lock(mutex_);
        stop_ = true;
    }
    cv_.notify_all();
    if (worker_.joinable()) worker_.join();
}

void SteamGrid::push(Job job) {
    {
        const std::lock_guard lock(mutex_);
        std::erase_if(jobs_, [](const Job& j) { return j.isDownload; });  // the last pick counts
        job.generation = generation_;
        done_ = sourceDone_ = false;
        jobs_.push_back(std::move(job));
        if (!worker_.joinable())
            worker_ = std::thread([this] {
                if (setup_) setup_();
                work();
            });
    }
    cv_.notify_all();
}

void SteamGrid::search(const std::string& name, Use use, const GridGame& game) {
    cancel();
    use_ = use;
    {
        const std::lock_guard lock(mutex_);
        state_ = State::Working;
    }
    Job job;
    job.name = name;
    job.game = game;
    job.use = use;
    push(std::move(job));
}

void SteamGrid::cancel() {
    {
        const std::lock_guard lock(mutex_);
        ++generation_;  // what is still running gives up
        jobs_.clear();
        steps_.clear();
        wanted_.clear();
        loaded_.clear();
        pictures_.clear();
        games_.clear();
        source_ = {};
        sourceDone_ = false;
        thumbs_.clear();
        done_ = false;
        state_ = State::Idle;
    }
    cv_.notify_all();
}

void SteamGrid::download(const GridPicture& picture) {
    Job job;
    job.isDownload = true;
    job.picture = picture;
    job.use = use_;
    push(std::move(job));
}

void SteamGrid::openSource(const GridPicture& picture, const std::string& path) {
    Job job;
    job.isDownload = job.isSource = true;
    job.picture = picture;
    job.path = path;
    push(std::move(job));
}

bool SteamGrid::takeSource(Pixels& out, bool& whole) {
    const std::lock_guard lock(mutex_);
    if (!sourceDone_) return false;
    sourceDone_ = false;
    out = std::move(source_);
    source_ = {};
    whole = sourceWhole_;
    return true;
}

std::vector<GridGame> SteamGrid::games() {
    const std::lock_guard lock(mutex_);
    return games_;
}

size_t SteamGrid::gameCount() {
    const std::lock_guard lock(mutex_);
    return games_.size();
}

SteamGrid::State SteamGrid::state() {
    const std::lock_guard lock(mutex_);
    return state_;
}

std::vector<GridPicture> SteamGrid::pictures() {
    const std::lock_guard lock(mutex_);
    return pictures_;
}

size_t SteamGrid::pictureCount() {
    const std::lock_guard lock(mutex_);
    return pictures_.size();
}

std::string SteamGrid::gameName() {
    const std::lock_guard lock(mutex_);
    return gameName_;
}

const GridPicture* SteamGrid::nextWanted() const {
    const auto it = std::find_if(wanted_.begin(), wanted_.end(), [this](const GridPicture& g) { return !loaded_.contains(g.key()); });
    return it == wanted_.end() ? nullptr : &*it;
}

void SteamGrid::want(std::vector<GridPicture> pictures) {
    bool more;
    {
        const std::lock_guard lock(mutex_);
        wanted_ = std::move(pictures);
        more = nextWanted() != nullptr;
    }
    if (more) cv_.notify_all();
}

void SteamGrid::forget(int64_t key) {
    const std::lock_guard lock(mutex_);
    loaded_.erase(key);
}

std::vector<SteamGrid::Thumb> SteamGrid::takeThumbs() {
    const std::lock_guard lock(mutex_);
    std::vector<Thumb> out;
    out.swap(thumbs_);
    return out;
}

bool SteamGrid::finished(std::string& fileName, bool& ok) {
    const std::lock_guard lock(mutex_);
    if (!done_) return false;
    done_ = false;
    fileName = doneName_;
    ok = doneOk_;
    return true;
}

bool SteamGrid::busy() {
    const std::lock_guard lock(mutex_);
    return working_ || !jobs_.empty() || !steps_.empty() || !thumbs_.empty() || done_ || sourceDone_ || nextWanted();
}

bool SteamGrid::stale(int generation) { return stop_ || generation_ != generation; }

void SteamGrid::setState(int generation, State s) {
    const std::lock_guard lock(mutex_);
    if (!stale(generation)) state_ = s;
}

// One thing at a time: a search or a picked picture, else the previews on screen, else more results.
void SteamGrid::work() {
    std::unique_ptr<http::Session> net;  // open while the page is
    for (;;) {
        Job job;
        Step step;
        GridPicture thumb;
        int generation = 0;
        enum { kNothing, kJob, kThumb, kStep } what = kNothing;
        {
            std::unique_lock lock(mutex_);
            working_ = false;
            cv_.wait(lock, [&] { return stop_ || !jobs_.empty() || !steps_.empty() || nextWanted() || (net && state_ == State::Idle); });
            if (stop_) return;
            generation = generation_;
            const GridPicture* next = nextWanted();
            if (!jobs_.empty()) {
                what = kJob;
                job = std::move(jobs_.front());
                jobs_.pop_front();
            } else if (next) {
                what = kThumb;
                thumb = *next;
            } else if (!steps_.empty()) {
                what = kStep;
                step = std::move(steps_.front());
                steps_.pop_front();
            }
            working_ = what != kNothing;
        }
        if (what == kNothing) {
            net.reset();
            continue;
        }
        if (!net) net = std::make_unique<http::Session>();
        if (what == kThumb) loadThumb(thumb, generation, *net);
        else if (what == kStep) runStep(std::move(step), *net);
        else if (job.isSource) runSource(job, *net);
        else if (job.isDownload) runDownload(job, *net);
        else runSearch(job, *net);
    }
}

void SteamGrid::runSearch(const Job& job, http::Session& net) {
    key_ = loadSteamGridKey(sdRoot_);
    offline_ = false;
    if (key_.empty()) return setState(job.generation, State::NoKey);
    std::vector<GridGame> games, all;
    for (const std::string& name : searchNames(job.name)) {
        const http::Response r = net.get(kApi + ("search/autocomplete/" + urlEncode(name)), key_, 1024 * 1024, generation_, job.generation, stop_);
        if (r.status == 401 || r.status == 403) return setState(job.generation, State::BadKey);
        if (r.status == 0 || r.status >= 500) return setState(job.generation, State::Offline);
        std::vector<GridGame> results;
        if (r.status == 200 && parseGridSearch(textOf(r), results)) games = matchGames(name, results);
        LOG("steamgrid: %s: %zu results, %zu fit", name.c_str(), results.size(), games.size());
        for (const auto* list : {&games, &results})  // those that fit first
            for (const GridGame& g : *list)
                if (std::none_of(all.begin(), all.end(), [&](const GridGame& o) { return o.id == g.id; })) all.push_back(g);
        if (!games.empty()) break;
    }
    if (job.game.id) {
        games = {job.game};
        if (std::none_of(all.begin(), all.end(), [&](const GridGame& o) { return o.id == job.game.id; })) all.insert(all.begin(), job.game);
    }
    {
        const std::lock_guard lock(mutex_);
        if (stale(job.generation)) return;
        games_ = std::move(all);
    }
    if (games.empty()) return setState(job.generation, State::NotFound);
    // Many games have a name that starts with the same single word.
    games.resize(std::min(games.size(), wordsOf(job.name).size() < 2 ? size_t(1) : kMaxGames));

    using Kind = GridPicture::Kind;
    std::deque<Step> steps;
    for (const auto& g : games) {
        const std::string rest = "/game/" + std::to_string(g.id) + "?types=static&nsfw=false&humor=any&mimes=image/png";
        const bool any = job.use == Use::Any, icon = any || job.use == Use::Icon;
        if (job.use == Use::Cover) steps.push_back({"grids" + rest + ",image/jpeg&dimensions=600x900,660x930,342x482", g.name, Kind::Grid, 0, job.generation});
        if (icon) steps.push_back({"grids" + rest + ",image/jpeg&dimensions=512x512,1024x1024", g.name, Kind::Grid, 0, job.generation});  // the right shape
        if (icon) steps.push_back({"icons" + rest + ",image/vnd.microsoft.icon", g.name, Kind::Icon, 0, job.generation});
        if (icon || job.use == Use::Cover) steps.push_back({"grids" + rest + ",image/jpeg", g.name, Kind::Grid, 0, job.generation});
        if (any || job.use == Use::Background) steps.push_back({"heroes" + rest + ",image/jpeg", g.name, Kind::Hero, 0, job.generation});
        if (any || job.use == Use::Logo) steps.push_back({"logos" + rest, g.name, Kind::Logo, 0, job.generation});
    }
    const std::lock_guard lock(mutex_);
    if (stale(job.generation)) return;
    gameName_ = games[0].name;
    steps_ = std::move(steps);
}

void SteamGrid::runStep(Step step, http::Session& net) {
    const std::string url = kApi + step.path + "&page=" + std::to_string(step.page);
    http::Response r;
    for (int attempt = 0; attempt < 2 && r.status == 0 && !stale(step.generation); ++attempt)
        r = net.get(url, key_, 1024 * 1024, generation_, step.generation, stop_);
    offline_ = offline_ || r.status == 0;
    std::vector<GridPicture> found;
    int total = 0;
    if (r.status == 200) parseGrids(textOf(r), step.kind, found, total);
    if (step.kind == GridPicture::Kind::Icon)  // the small ones last
        std::stable_sort(found.begin(), found.end(), [](const GridPicture& a, const GridPicture& b) { return a.width > b.width; });
    LOG("steamgrid: %s, %s page %d: %zu of %d (%ld)", step.game.c_str(), step.path.substr(0, step.path.find('/')).c_str(), step.page,
        found.size(), total, r.status);

    const std::lock_guard lock(mutex_);
    if (stale(step.generation)) return;
    for (auto& g : found) {
        const bool known = std::any_of(pictures_.begin(), pictures_.end(), [&](const GridPicture& o) { return o.key() == g.key(); });
        if (known || pictures_.size() >= kMaxResults) continue;
        g.game = step.game;
        pictures_.push_back(std::move(g));
    }
    ++step.page;
    if (!found.empty() && step.page < kMaxPages && step.page * kPageSize < total) steps_.push_front(std::move(step));
    if (!pictures_.empty()) state_ = State::Ready;
    else if (steps_.empty()) state_ = offline_ ? State::Offline : State::NotFound;
}

// The small copy, without the key: it is public.
void SteamGrid::loadThumb(const GridPicture& picture, int generation, http::Session& net) {
    http::Response t;
    for (int attempt = 0; attempt < 2 && t.status != 200 && !stale(generation); ++attempt)
        t = net.get(picture.thumb, {}, kMaxPicture, generation_, generation, stop_);
    if (t.status != 200) t.body.clear();
    const std::lock_guard lock(mutex_);
    if (stale(generation)) return;
    loaded_.insert(picture.key());
    thumbs_.push_back({picture.key(), std::move(t.body)});
}

void SteamGrid::runSource(const Job& job, http::Session& net) {
    Pixels p;
    if (isSteamGridUrl(job.picture.url)) {
        const http::Response r = net.get(job.picture.url, {}, kMaxPicture, generation_, job.generation, stop_);
        if (r.status == 200) p = decodePicture(r.body.data(), r.body.size());
    }
    const bool whole = !p.empty();
    if (std::string data; p.empty() && !job.path.empty() && fs::readFile(job.path, data, kMaxPicture))
        p = decodePicture(reinterpret_cast<const uint8_t*>(data.data()), data.size());
    const std::lock_guard lock(mutex_);
    if (stale(job.generation) || !jobs_.empty()) return;  // the page was left, or something else was picked
    source_ = std::move(p);
    sourceDone_ = true, sourceWhole_ = whole;
}

void SteamGrid::runDownload(const Job& job, http::Session& net) {
    static constexpr const char* kNames[] = {"sgdb-", "sgdb-icon-", "sgdb-hero-", "sgdb-logo-"};
    const http::Response r = isSteamGridUrl(job.picture.url) ? net.get(job.picture.url, {}, kMaxPicture, generation_, job.generation, stop_)
                                                             : http::Response {};
    bool png = isPng(r.body);
    std::string data(r.status == 200 && (png || isJpeg(r.body)) ? textOf(r) : std::string_view {});
    std::string base = kNames[int(job.picture.kind)];
    if (job.use != Use::Any && !data.empty()) {  // a background can be 10 MB: too slow to read each time it is shown
        const Pixels p = decodePicture(r.body.data(), r.body.size());
        png = job.use == Use::Logo || (job.use == Use::Icon && png);
        if (job.use == Use::Background) data = toJpeg(cropTo(p, kHeroW, kHeroH, busiestX(p, kHeroW, kHeroH)), 90), base = "sgdb-back-";
        else if (job.use == Use::Cover) data = toJpeg(cropTo(p, kCoverW, kCoverH), 90), base = "sgdb-cover-";
        else if (job.use == Use::Logo) data = toPng(fitInto(trimClear(p), kLogoW, kLogoH)), base = "sgdb-name-";
        else data = png ? toPng(fitInto(p, 512, 512)) : toJpeg(fitInto(p, 512, 512), 92);
    }
    std::string name = base + std::to_string(job.picture.id) + (png ? ".png" : ".jpg");
    const bool ok = !data.empty() && fs::makeDirs("/config/HolyLauncher/pictures") &&
                    fs::writeFileAtomic("/config/HolyLauncher/pictures/" + name, data);
    const std::lock_guard lock(mutex_);
    if (stale(job.generation)) return;
    if (std::any_of(jobs_.begin(), jobs_.end(), [](const Job& j) { return j.isDownload; })) return;  // another was picked since
    done_ = true;
    doneOk_ = ok;
    doneName_ = std::move(name);
}

}  // namespace ltnx
