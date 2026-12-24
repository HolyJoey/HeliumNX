// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/updates.hpp"

#include <dirent.h>
#include <yyjson.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <ctime>
#include <memory>
#include <optional>
#include <utility>

#include "core/fs.hpp"
#include "core/http.hpp"
#include "core/log.hpp"
#include "core/digest.hpp"
#include "core/zip.hpp"

namespace ltnx {
namespace {

constexpr const char* kReleases = "https://api.github.com/repos/HolyJoey/HolyLauncher/releases/latest";
constexpr const char* kStore = "https://switch.cdn.fortheusers.org/repo.json";
constexpr const char* kFile = "/config/HolyLauncher/updates.json";
constexpr const char* kNew = "/switch/HolyLauncher/HolyLauncher.nro.new";
constexpr const char* kOld = "/switch/HolyLauncher/HolyLauncher.nro.old";
constexpr const char* kZips = "https://switch.cdn.fortheusers.org/zips/";
constexpr size_t kMaxNro = 96 * 1024 * 1024;
constexpr uint64_t kRetryMs = 30 * 60 * 1000;

struct Doc {
    yyjson_doc* d;
    explicit Doc(std::string_view json) : d(yyjson_read(json.data(), json.size(), 0)) {}
    ~Doc() { yyjson_doc_free(d); }
    Doc(const Doc&) = delete;
    Doc& operator=(const Doc&) = delete;
    yyjson_val* root() const { return yyjson_doc_get_root(d); }
};

std::string str(yyjson_val* o, const char* key) {
    const char* s = yyjson_get_str(yyjson_obj_get(o, key));
    return s ? s : "";
}

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = char(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

// Letters and digits only, small.
std::string plain(std::string_view s) {
    std::string out;
    for (const char c : s)
        if (std::isalnum(static_cast<unsigned char>(c))) out += char(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

struct Version {
    std::vector<uint64_t> parts;
    std::string digits;
    bool date = false;
};

// The numbers a version starts with: "v1.2-beta" is 1.2. Nothing if it starts with a word.
std::optional<Version> versionOf(std::string_view s) {
    while (!s.empty() && s[0] == ' ') s.remove_prefix(1);
    if (!s.empty() && (s[0] == 'v' || s[0] == 'V')) s.remove_prefix(1);
    Version v;
    size_t i = 0;
    while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) {
        uint64_t n = 0;
        for (; i < s.size() && std::isdigit(static_cast<unsigned char>(s[i])); ++i) {
            n = std::min<uint64_t>(n * 10 + uint64_t(s[i] - '0'), 1'000'000'000'000);
            v.digits += s[i];
        }
        v.parts.push_back(n);
        if (i < s.size() && (s[i] == '.' || s[i] == '/' || s[i] == '_')) ++i;
    }
    if (v.parts.empty()) return {};
    auto year = [](uint64_t n) { return n >= 2000 && n < 2100; };
    if (v.parts.size() == 3 && year(v.parts[2]) && !year(v.parts[0])) std::rotate(v.parts.begin(), v.parts.begin() + 2, v.parts.end());
    v.date = year(v.parts[0]);
    while (v.parts.size() > 1 && v.parts.back() == 0) v.parts.pop_back();
    return v;
}

// Part of a web address: nothing that could lead elsewhere.
bool isPackageName(std::string_view s) {
    return !s.empty() && s.size() < 100 && s[0] != '.' && std::all_of(s.begin(), s.end(), [](unsigned char c) { return std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '+'; });
}

bool isNro(std::string_view d) { return d.size() >= 0x20 && d.substr(0x10, 4) == "NRO0"; }

int64_t dayOf(int64_t t) {
    const std::time_t time = t;
    std::tm tm {};
    localtime_r(&time, &tm);
    return int64_t(tm.tm_year) * 366 + tm.tm_yday;
}

bool isGitHubFile(std::string_view url) {
    for (const std::string_view start : {"https://github.com/HolyJoey/HolyLauncher/releases/download/", "https://release-assets.githubusercontent.com/",
                                         "https://objects.githubusercontent.com/"})
        if (url.starts_with(start)) return true;
    return false;
}

}  // namespace

bool newerVersion(std::string_view latest, std::string_view installed) {
    const auto a = versionOf(latest), b = versionOf(installed);
    if (!a || !b || a->date != b->date || a->digits == b->digits) return false;
    return a->parts > b->parts;
}

std::string releaseNotes(std::string_view md) {
    constexpr size_t kMost = 6000;
    std::string out;
    while (!md.empty() && out.size() < kMost) {
        const size_t end = std::min(md.find('\n'), md.size());
        std::string_view line = md.substr(0, end);
        md.remove_prefix(std::min(end + 1, md.size()));
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.remove_suffix(1);
        while (!line.empty() && (line.front() == ' ' || line.front() == '\t')) line.remove_prefix(1);
        const bool heading = line.starts_with('#');
        while (line.starts_with('#')) line.remove_prefix(1);
        const bool point = !heading && (line.starts_with("- ") || line.starts_with("* "));
        if (point) line.remove_prefix(2);
        while (line.starts_with(' ')) line.remove_prefix(1);
        if (heading && lower(line).starts_with("install")) break;
        if (line.empty() || line.starts_with("![") || line.starts_with('<')) continue;
        std::string text;
        for (size_t i = 0; i < line.size(); ++i) {
            const char c = line[i];
            if (c == '`' || (c == '*' && i + 1 < line.size() && line[i + 1] == '*') || (c == '*' && i > 0 && line[i - 1] == '*')) continue;
            if (c == ']' && i + 1 < line.size() && line[i + 1] == '(') {  // a link: only its words
                if (const size_t close = line.find(')', i); close != std::string_view::npos) {
                    i = close;
                    continue;
                }
            }
            if (c == '[' && line.find("](", i) != std::string_view::npos) continue;
            text += static_cast<unsigned char>(c) < 0x20 ? ' ' : c;
        }
        if (text.empty()) continue;
        if (!out.empty()) out += '\n';
        if (heading) out += "# ";
        else if (point) out += "- ";
        out += text;
    }
    if (out.size() > kMost) {
        size_t end = kMost;
        while (end > 0 && (static_cast<unsigned char>(out[end]) & 0xC0) == 0x80) --end;  // not in the middle of a letter
        out.resize(end);
    }
    return out;
}

bool parseRelease(std::string_view json, LauncherRelease& out) {
    const Doc doc(json);
    LauncherRelease r;
    r.version = str(doc.root(), "tag_name");
    if (r.version.size() > 1 && (r.version[0] == 'v' || r.version[0] == 'V')) r.version.erase(0, 1);
    if (!versionOf(r.version) || r.version.size() > 24) return false;
    size_t i = 0, n = 0;
    yyjson_val* a = nullptr;
    yyjson_arr_foreach(yyjson_obj_get(doc.root(), "assets"), i, n, a) {
        if (str(a, "name") != "HolyLauncher.nro") continue;
        r.url = str(a, "browser_download_url");
        r.size = yyjson_get_uint(yyjson_obj_get(a, "size"));
        const std::string digest = str(a, "digest");
        if (!digest.starts_with("sha256:") || digest.size() != 7 + 64 || !isGitHubFile(r.url) || r.size == 0 || r.size > kMaxNro) return false;
        r.sha256 = lower(std::string_view(digest).substr(7));
        r.notes = releaseNotes(str(doc.root(), "body"));
        out = std::move(r);
        return true;
    }
    return false;
}

bool parseStore(std::string_view json, const std::vector<AppEntry>& apps, const std::map<std::string, std::string>& installed,
                std::vector<AppUpdate>& out) {
    const Doc doc(json);
    yyjson_val* packages = yyjson_obj_get(doc.root(), "packages");
    if (!yyjson_is_arr(packages)) return false;
    std::map<std::string, const AppEntry*> byPath;
    std::multimap<std::string, const AppEntry*> byFile;  // by file name: people move apps to other folders
    for (const auto& e : apps) {
        if (e.kind != AppEntry::Kind::Homebrew) continue;
        const std::string path = lower(e.nroPath);
        byPath.emplace(path, &e);
        byFile.emplace(path.substr(path.rfind('/') + 1), &e);
    }
    out.clear();
    auto consider = [&](const AppEntry& e, yyjson_val* p, const std::string& noted) {
        const std::string version = str(p, "version");
        const bool newer = noted.empty() ? newerVersion(version, e.version) : newerVersion(version, noted) && plain(version) != plain(e.version);
        if (newer) out.push_back({e.nroPath, e.name, version, str(p, "name"), lower(str(p, "md5")), str(p, "binary")});
    };
    size_t i = 0, n = 0;
    yyjson_val* p = nullptr;
    yyjson_arr_foreach(packages, i, n, p) {
        const std::string binary = lower(str(p, "binary")), title = plain(str(p, "title"));
        if (!binary.ends_with(".nro") || title.empty()) continue;
        if (const auto it = byPath.find(binary); it != byPath.end()) {
            const auto note = installed.find(str(p, "name"));
            const std::string name = plain(it->second->name);
            // Some packages are more than the app: their version says nothing about it, unless the store noted it.
            const bool same = !name.empty() && (title.find(name) != std::string::npos || name.find(title) != std::string::npos);
            if (note != installed.end()) consider(*it->second, p, note->second);
            else if (same) consider(*it->second, p, "");
            continue;
        }
        const auto [from, to] = byFile.equal_range(binary.substr(binary.rfind('/') + 1));
        for (auto it = from; it != to; ++it)
            if (plain(it->second->name) == title) consider(*it->second, p, "");
    }
    std::sort(out.begin(), out.end(), [](const AppUpdate& a, const AppUpdate& b) { return std::pair(lower(a.name), a.path) < std::pair(lower(b.name), b.path); });
    out.erase(std::unique(out.begin(), out.end(), [](const AppUpdate& a, const AppUpdate& b) { return a.path == b.path; }), out.end());
    return true;
}

Unpacked unpackApp(std::string_view zip, const AppUpdate& u, std::string& nro) {
    std::vector<ZipFile> files;
    if (md5Hex(zip.data(), zip.size()) != u.md5 || !listZip(zip, files)) return Unpacked::Damaged;
    const std::string app = lower(u.file);
    const ZipFile* found = nullptr;
    for (const auto& f : files) {
        const std::string name = lower(f.name);
        if ("/" + name == app) found = &f;
        else if (name != "info.json" && name != "manifest.install") return Unpacked::MoreFiles;
    }
    return found && found->size <= kMaxNro && readZip(zip, *found, nro) && isNro(nro) ? Unpacked::Ok : Unpacked::Damaged;
}

std::string serializeUpdates(const UpdateInfo& u) {
    yyjson_mut_doc* d = yyjson_mut_doc_new(nullptr);
    yyjson_mut_val* root = yyjson_mut_obj(d);
    yyjson_mut_doc_set_root(d, root);
    auto add = [d](yyjson_mut_val* o, const char* key, const std::string& s) { yyjson_mut_obj_add_strncpy(d, o, key, s.data(), s.size()); };
    yyjson_mut_obj_add_sint(d, root, "checked", u.checked);
    if (!u.launcher.version.empty()) {
        yyjson_mut_val* l = yyjson_mut_obj_add_obj(d, root, "launcher");
        add(l, "version", u.launcher.version);
        add(l, "url", u.launcher.url);
        add(l, "sha256", u.launcher.sha256);
        yyjson_mut_obj_add_uint(d, l, "size", u.launcher.size);
        add(l, "notes", u.launcher.notes);
    }
    yyjson_mut_val* apps = yyjson_mut_obj_add_arr(d, root, "apps");
    for (const auto& a : u.apps) {
        yyjson_mut_val* o = yyjson_mut_arr_add_obj(d, apps);
        add(o, "path", a.path);
        add(o, "name", a.name);
        add(o, "version", a.version);
        add(o, "package", a.package);
        add(o, "md5", a.md5);
        add(o, "file", a.file);
    }
    yyjson_mut_val* done = yyjson_mut_obj_add_arr(d, root, "done");
    for (const auto& [path, version] : u.done) {
        yyjson_mut_val* o = yyjson_mut_arr_add_obj(d, done);
        add(o, "path", path);
        add(o, "version", version);
    }
    size_t size = 0;
    char* text = yyjson_mut_write(d, YYJSON_WRITE_ALLOW_INVALID_UNICODE, &size);
    std::string out = text ? std::string(text, size) : std::string();
    std::free(text);  // NOLINT: yyjson allocates with malloc
    yyjson_mut_doc_free(d);
    return out;
}

bool parseUpdates(std::string_view json, UpdateInfo& u) {
    const Doc doc(json);
    if (!yyjson_is_obj(doc.root())) return false;
    u = {};
    u.checked = yyjson_get_sint(yyjson_obj_get(doc.root(), "checked"));
    if (yyjson_val* l = yyjson_obj_get(doc.root(), "launcher")) {
        LauncherRelease r {str(l, "version"), str(l, "url"), str(l, "sha256"), yyjson_get_uint(yyjson_obj_get(l, "size")), str(l, "notes")};
        if (versionOf(r.version) && isGitHubFile(r.url) && r.sha256.size() == 64 && r.size > 0 && r.size <= kMaxNro) u.launcher = std::move(r);
    }
    size_t i = 0, n = 0;
    yyjson_val* a = nullptr;
    yyjson_arr_foreach(yyjson_obj_get(doc.root(), "apps"), i, n, a) u.apps.push_back({str(a, "path"), str(a, "name"), str(a, "version"), str(a, "package"), str(a, "md5"), str(a, "file")});
    yyjson_arr_foreach(yyjson_obj_get(doc.root(), "done"), i, n, a) u.done[str(a, "path")] = str(a, "version");
    return true;
}

Updater::Updater(std::string sdRoot, std::string version, std::function<void()> threadSetup)
    : root_(std::move(sdRoot)), version_(std::move(version)), setup_(std::move(threadSetup)) {}

Updater::~Updater() {
    stop_ = true;
    if (worker_.joinable()) worker_.join();
}

void Updater::load() {
    std::string text;
    if (fs::readFile(kFile, text)) parseUpdates(text, info_);
    // This one runs: the one from before an update and a download that was cut off can go.
    for (const char* old : {kOld, kNew, "/switch/HolyLauncher/HolyLauncher.nro.new.tmp"})
        if (fs::exists(old)) fs::removeFile(old);
}

bool Updater::due(int64_t unixNow, uint64_t now) const {
    return !working() && state_ != State::Ready && !installed_ && now >= retryAt_ && dayOf(unixNow) != dayOf(info_.checked);
}

void Updater::run(std::function<void()> job) {
    if (worker_.joinable()) worker_.join();  // it has ended: state_ is not working()
    error_.clear();
    worker_ = std::thread([this, job = std::move(job)] {
        if (setup_) setup_();
        job();
    });
}

void Updater::finish(State s, std::string error) {
    const std::lock_guard lock(mutex_);
    done_ = true;
    doneState_ = s;
    doneError_ = std::move(error);
}

void Updater::check(std::vector<AppEntry> apps, int64_t unixNow, uint64_t now) {
    if (working() || state_ == State::Ready) return;
    doneInfo_ = info_;
    retryAt_ = now + kRetryMs;
    run([this, apps = std::move(apps), unixNow] { runCheck(apps, unixNow); });
    state_ = State::Checking;
}

// What the HB App Store wrote down for the packages it installed (read only).
std::map<std::string, std::string> Updater::storeRecords() const {
    std::map<std::string, std::string> out;
    const std::string dir = "/switch/appstore/.get/packages";
    DIR* d = opendir((root_ + dir).c_str());
    if (!d) return out;
    while (const dirent* e = readdir(d)) {
        const std::string name = e->d_name;
        std::string text;
        if (name[0] == '.' || !fs::readFile(fs::join(fs::join(dir, name), "info.json"), text, 1024 * 1024)) continue;
        const Doc doc(text);
        if (std::string v = str(doc.root(), "version"); !v.empty()) out.emplace(name, std::move(v));
    }
    closedir(d);
    return out;
}

void Updater::runCheck(const std::vector<AppEntry>& apps, int64_t unixNow) {
    http::Session net;
    net.allowSeconds(60);
    UpdateInfo u;
    {
        const std::lock_guard lock(mutex_);
        u = doneInfo_;
    }
    const auto release = net.get(kReleases, "", 2 * 1024 * 1024, generation_, 0, stop_);
    if (release.status == 200 || release.status == 404) {  // 404: there is no release
        LauncherRelease r;
        const std::string_view body(reinterpret_cast<const char*>(release.body.data()), release.body.size());
        if (release.status == 200 && !parseRelease(body, r)) LOG("updates: the release has no file to use");
        u.launcher = std::move(r);
    }
    const auto store = net.get(kStore, "", 16 * 1024 * 1024, generation_, 0, stop_);
    if (stop_) return finish(State::Idle);
    if (store.status == 200) {
        const std::string_view body(reinterpret_cast<const char*>(store.body.data()), store.body.size());
        if (std::vector<AppUpdate> found; parseStore(body, apps, storeRecords(), found)) u.apps = std::move(found);
    }
    LOG("updates: GitHub %ld, store %ld, %zu apps with an update", release.status, store.status, u.apps.size());
    const bool answered = release.status != 0 && store.status != 0;
    if (answered) u.checked = unixNow;
    if (fs::makeDirs("/config/HolyLauncher")) fs::writeFileAtomic(kFile, serializeUpdates(u));
    {
        const std::lock_guard lock(mutex_);
        doneInfo_ = std::move(u);
    }
    if (answered) finish(State::Idle);
    else finish(State::Failed, "Could not reach the internet. It tries again later.");
}

void Updater::download() {
    if (working() || !hasLauncher()) return;
    if (!fs::exists(kOwnFile)) {
        state_ = State::Failed;
        error_ = "HolyLauncher must be in /switch/HolyLauncher/HolyLauncher.nro for this.";
        return;
    }
    got_ = 0;
    total_ = info_.launcher.size;
    shownPercent_ = -1;
    doneInfo_ = info_;
    run([this, r = info_.launcher] { runDownload(r); });
    state_ = State::Downloading;
}

void Updater::runDownload(const LauncherRelease& r) {
    http::Session net;
    net.allowSeconds(15 * 60);
    net.reportTo(&got_);
    std::string url = r.url;
    http::Response file;
    for (int hop = 0; hop < 4; ++hop) {  // GitHub sends on to where the file is
        if (!isGitHubFile(url)) break;
        file = net.get(url, "", size_t(r.size), generation_, 0, stop_);
        if (file.status < 300 || file.status >= 400) break;
        url = file.location;
    }
    if (file.status != 200) return finish(State::Failed, "The download did not finish. Try again.");
    const std::string_view data(reinterpret_cast<const char*>(file.body.data()), file.body.size());
    if (data.size() != r.size || !isNro(data) || sha256Hex(data.data(), data.size()) != r.sha256) {
        LOG("updates: the file is not what GitHub says it is (%zu bytes)", data.size());
        return finish(State::Failed, "The download is damaged and was thrown away. Try again.");
    }
    if (!fs::writeFileAtomic(kNew, data)) return finish(State::Failed, "Could not write it. Is the SD card full?");
    LOG("updates: got %s", r.version.c_str());
    finish(State::Ready);
}

void Updater::updateApp(const AppUpdate& u) {
    if (working() || state_ == State::Ready) return;
    if (!fs::canReplaceHomebrew(u.path) || !isPackageName(u.package) || u.md5.size() != 32) {
        state_ = State::Failed;
        error_ = "HolyLauncher does not update this one.";
        return;
    }
    got_ = total_ = 0;
    shownPercent_ = -1;
    doneInfo_ = info_;
    target_ = u.path, targetName_ = u.name;
    run([this, u] { runApp(u); });
    state_ = State::Downloading;
}

void Updater::runApp(const AppUpdate& u) {
    http::Response zip;
    {
        http::Session net;
        net.allowSeconds(15 * 60);
        net.reportTo(&got_, &total_);
        zip = net.get(kZips + u.package + ".zip", "", kMaxNro, generation_, 0, stop_);
    }
    if (zip.status != 200) return finish(State::Failed, "The download of " + u.name + " did not finish. Try again.");
    std::string nro;
    const Unpacked got = unpackApp({reinterpret_cast<const char*>(zip.body.data()), zip.body.size()}, u, nro);
    zip.body = {};
    if (got == Unpacked::Damaged) return finish(State::Failed, "The download is not what the store said it was. Look for updates again.");
    if (got == Unpacked::MoreFiles) {
        {
            const std::lock_guard lock(mutex_);
            doneMoreFiles_ = true;
        }
        return finish(State::Failed, u.name + " has more files. Press A again for the HB App Store.");
    }
    if (!fs::replaceHomebrew(u.path, nro)) return finish(State::Failed, "Could not replace " + u.name + ". The old one is still there.");
    UpdateInfo now;
    {
        const std::lock_guard lock(mutex_);
        doneInfo_.done[u.path] = u.version;
        now = doneInfo_;
    }
    fs::writeFileAtomic(kFile, serializeUpdates(now));
    finish(State::Idle);
}

bool Updater::takeUpdated(std::string& name) {
    if (updated_.empty()) return false;
    name = std::exchange(updated_, {});
    return true;
}

bool Updater::install() {
    const bool ok = state_ == State::Ready && fs::fileSize(kNew) == long(info_.launcher.size) && fs::renameFile(kOwnFile, kOld);
    if (ok && fs::renameFile(kNew, kOwnFile)) {
        LOG("updates: %s is in place", info_.launcher.version.c_str());
        installed_ = true;
        state_ = State::Idle;
        return true;
    }
    if (ok) fs::renameFile(kOld, kOwnFile);  // as it was
    state_ = State::Failed;
    error_ = "Could not replace the file. Nothing changed.";
    return false;
}

bool Updater::poll(bool& found) {
    found = false;
    {
        const std::lock_guard lock(mutex_);
        if (done_) {
            done_ = false;
            const bool checked = state_ == State::Checking;
            state_ = doneState_;
            error_ = std::move(doneError_);
            info_ = doneInfo_;
            found = checked && hasLauncher();
            if (std::exchange(doneMoreFiles_, false)) needStore_.insert(target_);
            if (!target_.empty() && state_ == State::Idle) updated_ = targetName_;
            target_.clear();
            return true;
        }
    }
    if (state_ != State::Downloading || percent() == shownPercent_) return false;
    shownPercent_ = percent();
    return true;
}

int Updater::percent() const {
    const uint64_t total = total_;
    return total ? int(std::min<uint64_t>(100, got_ * 100 / total)) : 0;
}

bool Updater::hasLauncher() const { return !installed_ && newerVersion(info_.launcher.version, version_); }

std::string Updater::notes() const {
    const LauncherRelease& r = info_.launcher;
    return r.version == version_ || newerVersion(r.version, version_) ? r.notes : std::string();
}

std::vector<AppUpdate> Updater::apps(const std::vector<AppEntry>& catalog) const {
    std::vector<AppUpdate> out;
    for (const auto& a : info_.apps) {
        if (const auto it = info_.done.find(a.path); it != info_.done.end() && it->second == a.version) continue;
        for (const auto& e : catalog)
            if (e.kind == AppEntry::Kind::Homebrew && e.nroPath == a.path && plain(e.version) != plain(a.version)) {
                out.push_back(a);
                break;
            }
    }
    return out;
}

}  // namespace ltnx
