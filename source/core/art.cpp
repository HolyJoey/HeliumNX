// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/art.hpp"
#include "core/i18n.hpp"


#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <memory>

#include "core/fs.hpp"
#include "core/http.hpp"
#include "core/json.hpp"
#include "core/log.hpp"
#include "core/steamgrid_api.hpp"
#include "core/steamgrid_key.hpp"
#include "core/text.hpp"
#include "gfx/pixels.hpp"

namespace ltnx {
namespace {

constexpr const char* kFolder = "/config/HeliumNX/art";
constexpr const char* kIndex = "/config/HeliumNX/art/art.json";
constexpr const char* kApi = "https://www.steamgriddb.com/api/v2/";
constexpr uint64_t kRetryNothing = 30 * 86400;  // nothing found: look again after a month
constexpr uint64_t kRetryAll = 3 * 3600;  // nothing for any app at all: rather the site had a problem (issue 15)
constexpr size_t kSuspicious = 5;  // that many games without one result
constexpr auto kRetryOffline = std::chrono::minutes(3);
constexpr size_t kMaxPicture = 24 * 1024 * 1024;

const char* suffixOf(ArtKind kind) { return kind == ArtKind::Hero ? "-back.jpg" : kind == ArtKind::Cover ? "-cover.jpg" : "-logo.png"; }

// A file name for any key: 64-bit FNV-1a.
std::string nameOf(const std::string& key, ArtKind kind) {
    uint64_t h = 14695981039346656037ULL;
    for (const char c : key) h = (h ^ uint8_t(c)) * 1099511628211ULL;
    char b[40];
    std::snprintf(b, sizeof b, "%016llx%s", static_cast<unsigned long long>(h), suffixOf(kind));
    return b;
}

std::string pathOf(const std::string& key, ArtKind kind) { return std::string(kFolder) + "/" + nameOf(key, kind); }

bool hasNothing(const ArtRecord& r) { return !r.hero && !r.cover && !r.logo; }

bool due(const ArtRecord& r, uint64_t now, uint64_t wait) {
    if (r.hero && r.cover && r.logo) return false;
    return !r.tried || (hasNothing(r) && now > r.tried + wait);
}

}  // namespace

bool parseArt(std::string_view json, ArtIndex& out) {
    const json::Doc doc(json);
    if (!doc) return false;
    yyjson_val* apps = yyjson_obj_get(doc.root(), "apps");
    const bool ok = yyjson_is_obj(apps);
    if (ok) {
        ArtIndex index;
        size_t i, max;
        yyjson_val *k, *v;
        yyjson_obj_foreach(apps, i, max, k, v) {
            ArtRecord r;
            r.hero = yyjson_get_bool(yyjson_obj_get(v, "back"));
            r.cover = yyjson_get_bool(yyjson_obj_get(v, "cover"));
            r.logo = yyjson_get_bool(yyjson_obj_get(v, "logo"));
            r.tried = uint64_t(std::max<int64_t>(0, yyjson_get_sint(yyjson_obj_get(v, "tried"))));
            if (const char* game = yyjson_get_str(yyjson_obj_get(v, "game"))) r.game = game;
            r.backId = std::max<int64_t>(0, yyjson_get_sint(yyjson_obj_get(v, "backId")));
            index[yyjson_get_str(k)] = std::move(r);
        }
        out = std::move(index);
    }
    return ok;
}

std::string serializeArt(const ArtIndex& index) {
    yyjson_mut_doc* doc = yyjson_mut_doc_new(nullptr);
    yyjson_mut_val* root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);
    yyjson_mut_obj_add_int(doc, root, "version", 1);
    yyjson_mut_val* apps = yyjson_mut_obj_add_obj(doc, root, "apps");
    for (const auto& [key, r] : index) {
        yyjson_mut_val* v = yyjson_mut_obj_add_obj(doc, apps, key.c_str());  // index outlives the write
        if (r.hero) yyjson_mut_obj_add_bool(doc, v, "back", true);
        if (r.cover) yyjson_mut_obj_add_bool(doc, v, "cover", true);
        if (r.logo) yyjson_mut_obj_add_bool(doc, v, "logo", true);
        if (r.tried) yyjson_mut_obj_add_sint(doc, v, "tried", int64_t(r.tried));
        if (!r.game.empty()) yyjson_mut_obj_add_str(doc, v, "game", r.game.c_str());
        if (r.backId) yyjson_mut_obj_add_sint(doc, v, "backId", r.backId);
    }
    return json::finish(doc, YYJSON_WRITE_PRETTY_TWO_SPACES);
}

ArtStore::~ArtStore() {
    {
        const std::lock_guard lock(mutex_);
        stop_ = true;
        ++generation_;
    }
    cv_.notify_all();
    if (worker_.joinable()) worker_.join();
}

void ArtStore::load() {
    std::string text;
    if (fs::readFile(kIndex, text)) parseArt(text, shown_);
    const std::lock_guard lock(mutex_);
    index_ = shown_;
}

void ArtStore::want(std::vector<Ask> order) {
    {
        const std::lock_guard lock(mutex_);
        asks_ = std::move(order);
        if (enabled_ && !worker_.joinable() && !asks_.empty())
            worker_ = std::thread([this] {
                if (setup_) setup_();
                work();
            });
    }
    cv_.notify_all();
}

void ArtStore::setEnabled(bool on) {
    std::vector<Ask> asks;
    {
        const std::lock_guard lock(mutex_);
        if (enabled_ == on) return;
        enabled_ = on;
        trouble_ = Trouble::None;
        if (!on) ++generation_;  // what is still running gives up
        asks = asks_;
    }
    want(std::move(asks));
}

bool ArtStore::poll() {
    const std::lock_guard lock(mutex_);
    if (!changed_) return false;
    changed_ = false;
    shown_ = index_;
    return true;
}

void ArtStore::refresh(const std::string& key) {
    {
        const std::lock_guard lock(mutex_);
        ++generation_;
        trouble_ = Trouble::None;
        if (!key.empty()) redo_.insert(key);
        else for (const auto& a : asks_) redo_.insert(a.key);
    }
    cv_.notify_all();
}

void ArtStore::rest(bool on) {
    {
        const std::lock_guard lock(mutex_);
        if (resting_ == on) return;
        resting_ = on;
        if (on) ++generation_;  // the app that is being looked up starts over afterwards
    }
    cv_.notify_all();
}

void ArtStore::retry() {
    {
        const std::lock_guard lock(mutex_);
        ++generation_;
        trouble_ = Trouble::None;
    }
    cv_.notify_all();
}

bool ArtStore::needsKey() {
    const std::lock_guard lock(mutex_);
    return enabled_ && (trouble_ == Trouble::NoKey || trouble_ == Trouble::BadKey);
}

std::string ArtStore::file(const std::string& key, ArtKind kind) const {
    const auto it = shown_.find(key);
    if (it == shown_.end()) return {};
    const ArtRecord& r = it->second;
    const bool there = kind == ArtKind::Hero ? r.hero : kind == ArtKind::Cover ? r.cover : r.logo;
    return there ? sdRoot_ + pathOf(key, kind) : std::string();
}

bool ArtStore::busy() {
    const std::lock_guard lock(mutex_);
    return working_;
}

std::string ArtStore::status() {
    const std::lock_guard lock(mutex_);
    size_t done = 0, with = 0;
    for (const auto& a : asks_)
        if (const auto it = index_.find(a.key); it != index_.end() && it->second.tried) {
            if (!redo_.contains(a.key)) ++done;
            if (it->second.hero || it->second.cover || it->second.logo) ++with;
        }
    std::string found = trf("{0} of {1} apps have art", std::to_string(with), std::to_string(asks_.size()));
    if (!enabled_) return found;
    if (trouble_ == Trouble::NoKey) return tr("Needs your SteamGridDB key");
    if (trouble_ == Trouble::BadKey) return tr("SteamGridDB did not accept the key");
    if (trouble_ == Trouble::Offline && done < asks_.size()) return http::noAnswer(tr("Waiting for the internet, ") + found);
    if (resting_ && done < asks_.size()) return tr("Paused while a game is open, ") + found;
    if (done < asks_.size()) return trf("Getting it, {0} of {1}", std::to_string(done), std::to_string(asks_.size()));
    return found;
}

bool ArtStore::pick(Ask& out) {
    if (!enabled_) return false;
    const auto now = uint64_t(std::time(nullptr));
    const uint64_t wait = nothingAtAll() ? kRetryAll : kRetryNothing;
    for (const auto& a : asks_) {
        const auto it = index_.find(a.key);
        if (it != index_.end() && !redo_.contains(a.key) && !due(it->second, now, wait)) continue;
        out = a;
        return true;
    }
    return false;
}

bool ArtStore::nothingAtAll() const {
    return size_t(std::count_if(asks_.begin(), asks_.end(), [](const Ask& a) { return a.game; })) >= kSuspicious &&
           std::all_of(index_.begin(), index_.end(), [](const auto& r) { return hasNothing(r.second); });
}

void ArtStore::store(const std::string& key, const ArtRecord& record) {
    index_[key] = record;
    changed_ = true;
    if (fs::makeDirs(kFolder)) fs::writeFileAtomic(kIndex, serializeArt(index_));
}

void ArtStore::work() {
    std::unique_ptr<http::Session> net;
    std::string key;
    int keyOf = -1;  // the generation the key was read in: it can be changed at any time
    std::unique_lock lock(mutex_);
    while (!stop_) {
        Ask ask;
        const bool wait = trouble_ == Trouble::NoKey || trouble_ == Trouble::BadKey;
        if (wait || resting_ || !pick(ask)) {
            working_ = false;
            net.reset();  // no open connection while there is nothing to do
            const int before = generation_;
            const auto ready = [&] {
                Ask next;
                if (resting_) return stop_.load();
                return stop_ || (trouble_ != Trouble::NoKey && trouble_ != Trouble::BadKey && pick(next)) || (wait && generation_ != before);
            };
            if (!wait && enabled_ && nothingAtAll()) cv_.wait_for(lock, std::chrono::hours(1), ready);  // the console may stay on for days
            else cv_.wait(lock, ready);
            continue;
        }
        working_ = true;
        const int generation = generation_;
        lock.unlock();
        if (key.empty() || !net || keyOf != generation) key = loadSteamGridKey(), keyOf = generation;
        bool ok = false;
        if (!key.empty()) {
            if (!net) net = std::make_unique<http::Session>();
            ok = fetch(ask, *net, key);
        }
        lock.lock();
        if (key.empty() && generation == generation_) trouble_ = Trouble::NoKey;  // else one was saved just now
        if (generation != generation_ || ok || trouble_ == Trouble::NoKey || trouble_ == Trouble::BadKey) {
            if (ok) trouble_ = Trouble::None;
            continue;
        }
        trouble_ = Trouble::Offline;
        working_ = false;
        net.reset();
        cv_.wait_for(lock, kRetryOffline, [&] { return stop_ || generation_ != generation; });
    }
}

bool ArtStore::fetch(const Ask& ask, http::Session& net, const std::string& key) {
    const int generation = generation_;
    ArtRecord record;
    bool again = false;
    {
        const std::lock_guard lock(mutex_);
        again = redo_.contains(ask.key);
        if (const auto it = index_.find(ask.key); it != index_.end()) record = it->second;
    }
    auto finish = [&](bool complete) {
        const std::lock_guard lock(mutex_);
        if (generation != generation_) return false;
        if (complete) record.tried = std::max(record.tried + 1, uint64_t(std::time(nullptr))), redo_.erase(ask.key);
        store(ask.key, record);
        return true;
    };
    const auto refused = [&](const http::Response& r) {
        if (r.status != 401 && r.status != 403) return false;
        const std::lock_guard lock(mutex_);
        if (generation == generation_) trouble_ = Trouble::BadKey;  // else it was the key from before
        return true;
    };
    // One word that is not known to be a game ("Daybreak") would find some game of that name.
    if (!ask.gridGame && !ask.game && ask.name.find(' ') == std::string::npos) return finish(true);

    std::vector<GridGame> games;
    long status = 0;  // of the last search, for the log
    size_t results = 0;
    if (ask.gridGame) games.push_back({ask.gridGame, ask.gridName});
    for (const std::string& name : ask.gridGame ? std::vector<std::string> {} : searchNames(ask.name)) {
        const http::Response r = net.get(kApi + ("search/autocomplete/" + urlEncode(name)), key, 1024 * 1024, generation_, generation, stop_);
        if (refused(r)) return false;
        if (r.status != 200 && r.status != 404) return false;
        std::vector<GridGame> found;
        if (parseGridSearch(r.text(), found)) games = matchGames(name, found);
        status = r.status, results = found.size();
        if (!ask.game) {  // homebrew: only a game of that very name, or one that has all of a long one ("Mod Manager" is in many)
            const bool longName = std::count(ask.name.begin(), ask.name.end(), ' ') >= 2;
            std::erase_if(games, [&](const GridGame& g) {
                const std::string a = lower(g.name), b = lower(ask.name);
                return longName ? a.find(b) == std::string::npos : a != b;
            });
            break;
        }
        if (!games.empty()) break;
    }
    if (games.empty()) {
        LOG("art: nothing for %s (%ld, %zu results)", ask.name.c_str(), status, results);
        return finish(true);
    }
    const bool other = ask.gridGame || record.game != games[0].name;  // what is there may be of the wrong game
    record.game = games[0].name;

    struct Want {
        ArtKind kind;
        const char* path;
        const char* query;
        GridPicture::Kind grid;
        bool* there;
    } wants[] = {{ArtKind::Hero, "heroes", "&mimes=image/png,image/jpeg", GridPicture::Kind::Hero, &record.hero},
                 {ArtKind::Cover, "grids", "&dimensions=600x900&mimes=image/png,image/jpeg", GridPicture::Kind::Grid, &record.cover},
                 {ArtKind::Logo, "logos", "&mimes=image/png", GridPicture::Kind::Logo, &record.logo}};
    for (const auto& w : wants) {
        if (*w.there && !again) continue;
        bool got = false;
        std::vector<GridPicture> found;
        for (size_t g = 0; g < games.size() && g < 2 && found.empty(); ++g) {  // then its next best edition
            const std::string url = kApi + std::string(w.path) + "/game/" + std::to_string(games[g].id) + "?types=static&nsfw=false&humor=false" + w.query;
            const http::Response r = net.get(url, key, 1024 * 1024, generation_, generation, stop_);
            if (refused(r) || (r.status != 200 && r.status != 404)) return false;
            int total = 0;
            if (r.status == 200) parseGrids(r.text(), w.grid, found, total);
        }
        for (size_t i = 0; i < found.size() && i < 3 && !got; ++i) {  // the best rated that can be read
            const http::Response r = net.get(found[i].url, {}, kMaxPicture, generation_, generation, stop_);
            if (generation != generation_ || r.status == 0) return false;
            if (r.status != 200) continue;
            Pixels p = decodePicture(r.body.data(), r.body.size());
            if (p.empty()) continue;
            std::string data;
            if (w.kind == ArtKind::Hero) data = toJpeg(cropTo(p, kHeroW, kHeroH, busiestX(p, kHeroW, kHeroH)), 90);
            else if (w.kind == ArtKind::Cover) data = toJpeg(cropTo(p, kCoverW, kCoverH), 90);
            else data = toPng(fitInto(trimClear(p), kLogoW, kLogoH));
            if (data.empty()) continue;
            const std::lock_guard lock(mutex_);  // refresh() deletes files under it
            if (generation != generation_) return false;
            if (!fs::makeDirs(kFolder) || !fs::writeFileAtomic(pathOf(ask.key, w.kind), data)) {
                LOG("art: could not save for %s", ask.name.c_str());
                break;
            }
            *w.there = got = true;
            if (w.kind == ArtKind::Hero) record.backId = found[i].id;
            store(ask.key, record);  // shown at once
        }
        if (!got && other) *w.there = false;
    }
    LOG("art: %s is %s:%s%s%s", ask.name.c_str(), record.game.c_str(), record.hero ? " background" : "", record.cover ? " cover" : "",
        record.logo ? " logo" : "");
    return finish(true);
}

}  // namespace ltnx
