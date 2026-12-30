// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/steamgrid.hpp"

#include <dirent.h>
#include <sys/stat.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <ctime>

#include "core/art.hpp"
#include "core/fs.hpp"
#include "core/http.hpp"
#include "core/json.hpp"
#include "core/log.hpp"
#include "core/steamgrid_key.hpp"
#include "core/looks.hpp"
#include "core/text.hpp"
#include "gfx/pixels.hpp"
#include "gfx/at_end.hpp"

namespace ltnx {
namespace {

constexpr const char* kApi = "https://www.steamgriddb.com/api/v2/";
constexpr size_t kMaxPicture = 20 * 1024 * 1024;
constexpr size_t kMaxResults = 1000;
constexpr size_t kMaxGames = 5;  // the game, then its other editions
constexpr int kPageSize = 50, kMaxPages = 8;

bool isPng(const std::vector<unsigned char>& d) { return d.size() > 8 && d[0] == 0x89 && d[1] == 'P' && d[2] == 'N' && d[3] == 'G'; }
bool isJpeg(const std::vector<unsigned char>& d) { return d.size() > 3 && d[0] == 0xFF && d[1] == 0xD8 && d[2] == 0xFF; }

}  // namespace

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

bool SteamGrid::noMemory() {
    const std::lock_guard lock(mutex_);
    return doneNoMemory_;
}

bool SteamGrid::busy() {
    const std::lock_guard lock(mutex_);
    return working_ || !jobs_.empty() || !steps_.empty() || !thumbs_.empty() || done_ || sourceDone_ || nextWanted();
}

bool SteamGrid::stale(int generation) { return stop_ || generation_ != generation; }

void SteamGrid::rest(bool on) {
    {
        const std::lock_guard lock(mutex_);
        resting_ = on;
    }
    cv_.notify_all();
}

void SteamGrid::setState(int generation, State s) {
    const std::lock_guard lock(mutex_);
    if (!stale(generation)) state_ = s;
}

// One thing at a time: a search or a picked picture, else the previews on screen, else more results.
void SteamGrid::work() {
    const AtEnd atEnd;  // whole pictures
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
            cv_.wait(lock, [&] { return stop_ || (resting_ ? net != nullptr : !jobs_.empty() || !steps_.empty() || nextWanted() || (net && state_ == State::Idle)); });
            if (stop_) return;
            generation = generation_;
            const GridPicture* next = nextWanted();
            if (resting_) what = kNothing;
            else if (!jobs_.empty()) {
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
        if (r.status == 200 && parseGridSearch(r.text(), results)) games = matchGames(name, results);
        LOG("steamgrid: %s: %zu results, %zu fit (%ld, %zu bytes)", name.c_str(), results.size(), games.size(), r.status, r.body.size());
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
    if (r.status == 200) parseGrids(r.text(), step.kind, found, total);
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
    std::string data(r.status == 200 && (png || isJpeg(r.body)) ? r.text() : std::string_view {});
    std::string base = kNames[int(job.picture.kind)];
    bool noMemory = false;
    if (job.use != Use::Any && !data.empty()) {  // a background can be 10 MB: too slow to read each time it is shown
        const Pixels p = decodePicture(r.body.data(), r.body.size());
        png = job.use == Use::Logo || (job.use == Use::Icon && png);
        if (job.use == Use::Background) data = toJpeg(cropTo(p, kHeroW, kHeroH, busiestX(p, kHeroW, kHeroH)), 90), base = "sgdb-back-";
        else if (job.use == Use::Cover) data = toJpeg(cropTo(p, kCoverW, kCoverH), 90), base = "sgdb-cover-";
        else if (job.use == Use::Logo) data = toPng(fitInto(trimClear(p), kLogoW, kLogoH)), base = "sgdb-name-";
        else data = png ? toPng(fitInto(p, 512, 512)) : toJpeg(fitInto(p, 512, 512), 92);
        noMemory = p.noMemory || (!p.empty() && data.empty());
    }
    std::string name = base + std::to_string(job.picture.id) + (png ? ".png" : ".jpg");
    const bool ok = !data.empty() && fs::makeDirs("/config/HeliumNX/pictures") &&
                    fs::writeFileAtomic("/config/HeliumNX/pictures/" + name, data);
    const std::lock_guard lock(mutex_);
    if (stale(job.generation)) return;
    if (std::any_of(jobs_.begin(), jobs_.end(), [](const Job& j) { return j.isDownload; })) return;  // another was picked since
    done_ = true;
    doneOk_ = ok;
    doneNoMemory_ = noMemory;
    doneName_ = std::move(name);
}

}  // namespace ltnx
