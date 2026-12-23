#include "core/steamgrid.hpp"

#include <dirent.h>
#include <sys/stat.h>
#include <yyjson.h>

#include <algorithm>
#include <cctype>
#include <cstdio>

#include "core/fs.hpp"
#include "core/http.hpp"
#include "core/log.hpp"
#include "core/looks.hpp"

namespace ltnx {
namespace {

constexpr const char* kApi = "https://www.steamgriddb.com/api/v2/";
constexpr size_t kMaxPicture = 8 * 1024 * 1024;
constexpr size_t kMaxResults = 24;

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

}  // namespace

std::string findSteamGridKey(std::string_view text) {
    const std::string l = lower(text);
    for (std::string_view name : {"steamgrid", "steam_grid", "steam-grid", "sgdb"}) {
        for (size_t at = l.find(name); at != std::string::npos; at = l.find(name, at + 1))
            if (std::string key = hexWord(text, at, at + 160); !key.empty()) return key;
    }
    return {};
}

std::string loadSteamGridKey(const std::string& sdRoot) {
    std::string text;
    if (fs::readFile("/config/TilesNX/steamgriddb.txt", text, 4096))
        if (std::string key = hexWord(text, 0, text.size()); !key.empty()) return key;
    for (const char* folder : {"/config/CardsNX", "/switch/CardsNX", "/config/SwitchU"})
        if (std::string key = keyInFolder(sdRoot, folder, 2); !key.empty()) {
            if (!fs::makeDirs("/config/TilesNX") || !fs::writeFileAtomic("/config/TilesNX/steamgriddb.txt", key + "\n"))
                LOG("steamgrid: could not save the key in our own file");
            return key;
        }
    return {};
}

bool parseGridSearch(std::string_view json, int64_t& gameId) {
    yyjson_doc* doc = yyjson_read(json.data(), json.size(), 0);
    if (!doc) return false;
    gameId = yyjson_get_sint(yyjson_obj_get(yyjson_arr_get_first(dataOf(doc)), "id"));
    yyjson_doc_free(doc);
    return gameId > 0;
}

bool parseGrids(std::string_view json, std::vector<GridPicture>& out) {
    out.clear();
    yyjson_doc* doc = yyjson_read(json.data(), json.size(), 0);
    if (!doc) return false;
    yyjson_val* data = dataOf(doc);
    size_t i, max;
    yyjson_val* v;
    yyjson_arr_foreach(data, i, max, v) {
        GridPicture g;
        g.id = yyjson_get_sint(yyjson_obj_get(v, "id"));
        const char* url = yyjson_get_str(yyjson_obj_get(v, "url"));
        const char* thumb = yyjson_get_str(yyjson_obj_get(v, "thumb"));
        g.url = url ? url : "";
        g.thumb = thumb ? thumb : g.url;
        g.width = int(yyjson_get_sint(yyjson_obj_get(v, "width")));
        g.height = int(yyjson_get_sint(yyjson_obj_get(v, "height")));
        if (g.id > 0 && isSteamGridUrl(g.url) && isSteamGridUrl(g.thumb) && out.size() < kMaxResults) out.push_back(std::move(g));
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
        jobs_.clear();
        job.generation = ++generation_;  // what is still running gives up
        done_ = false;
        jobs_.push_back(std::move(job));
        if (!worker_.joinable())
            worker_ = std::thread([this] {
                if (setup_) setup_();
                work();
            });
    }
    cv_.notify_all();
}

void SteamGrid::search(const std::string& name) {
    {
        const std::lock_guard lock(mutex_);
        pictures_.clear();
        thumbs_.clear();
        state_ = State::Working;
    }
    Job job;
    job.name = name;
    push(std::move(job));
}

void SteamGrid::cancel() {
    const std::lock_guard lock(mutex_);
    ++generation_;
    jobs_.clear();
    pictures_.clear();
    thumbs_.clear();
    done_ = false;
    state_ = State::Idle;
}

void SteamGrid::download(const GridPicture& picture) {
    Job job;
    job.isDownload = true;
    job.picture = picture;
    push(std::move(job));
}

SteamGrid::State SteamGrid::state() {
    const std::lock_guard lock(mutex_);
    return state_;
}

std::vector<GridPicture> SteamGrid::pictures() {
    const std::lock_guard lock(mutex_);
    return pictures_;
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
    return working_ || !jobs_.empty() || !thumbs_.empty() || done_;
}

bool SteamGrid::stale(int generation) { return stop_ || generation_ != generation; }

void SteamGrid::setState(int generation, State s) {
    const std::lock_guard lock(mutex_);
    if (!stale(generation)) state_ = s;
}

void SteamGrid::work() {
    for (;;) {
        Job job;
        {
            std::unique_lock lock(mutex_);
            working_ = false;
            cv_.wait(lock, [this] { return stop_ || !jobs_.empty(); });
            if (stop_) return;
            job = std::move(jobs_.front());
            jobs_.pop_front();
            working_ = true;
        }
        if (job.isDownload) runDownload(job);
        else runSearch(job);
    }
}

void SteamGrid::runSearch(const Job& job) {
    const std::string key = loadSteamGridKey(sdRoot_);
    if (key.empty()) return setState(job.generation, State::NoKey);
    auto ask = [&](const std::string& path) { return http::get(kApi + path, key, 1024 * 1024, generation_, job.generation, stop_); };

    http::Response r = ask("search/autocomplete/" + urlEncode(job.name));
    if (r.status == 401 || r.status == 403) return setState(job.generation, State::BadKey);
    if (r.status == 0 || r.status >= 500) return setState(job.generation, State::Offline);
    int64_t game = 0;
    if (r.status != 200 || !parseGridSearch(textOf(r), game)) return setState(job.generation, State::NotFound);

    r = ask("grids/game/" + std::to_string(game) + "?types=static&mimes=image/png,image/jpeg&nsfw=false&humor=false&dimensions=512x512,1024x1024");
    std::vector<GridPicture> found;
    if (r.status != 200) return setState(job.generation, r.status == 0 ? State::Offline : State::NotFound);
    if (!parseGrids(textOf(r), found) || found.empty()) return setState(job.generation, State::NotFound);
    {
        const std::lock_guard lock(mutex_);
        if (stale(job.generation)) return;
        pictures_ = found;
        state_ = State::Ready;
    }
    for (const auto& g : found) {  // the small copies, without the key: they are public
        if (stale(job.generation)) return;
        http::Response t = http::get(g.thumb, {}, kMaxPicture, generation_, job.generation, stop_);
        if (t.status != 200) t.body.clear();
        const std::lock_guard lock(mutex_);
        if (stale(job.generation)) return;
        thumbs_.push_back({g.id, std::move(t.body)});
    }
}

void SteamGrid::runDownload(const Job& job) {
    const http::Response r = isSteamGridUrl(job.picture.url) ? http::get(job.picture.url, {}, kMaxPicture, generation_, job.generation, stop_)
                                                             : http::Response {};
    const bool png = isPng(r.body);
    std::string name = "sgdb-" + std::to_string(job.picture.id) + (png ? ".png" : ".jpg");
    const bool ok = r.status == 200 && (png || isJpeg(r.body)) && fs::makeDirs("/config/TilesNX/pictures") &&
                    fs::writeFileAtomic("/config/TilesNX/pictures/" + name, textOf(r));
    const std::lock_guard lock(mutex_);
    if (stale(job.generation)) return;
    done_ = true;
    doneOk_ = ok;
    doneName_ = std::move(name);
}

}  // namespace ltnx
