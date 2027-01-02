// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/updates.hpp"
#include "core/i18n.hpp"

#include <dirent.h>

#include <algorithm>
#include <ctime>
#include <memory>
#include <vector>
#include <utility>

#include "core/digest.hpp"
#include "core/fs.hpp"
#include "core/clock.hpp"
#include "core/http.hpp"
#include "core/json.hpp"
#include "core/log.hpp"
#include "core/nro.hpp"
#include "core/text.hpp"
#include "core/versions.hpp"
#include "core/zip.hpp"

namespace ltnx {
using json::str;

namespace {

constexpr const char* kReleases = "https://api.github.com/repos/HolyJoey/HeliumNX/releases/latest";
constexpr const char* kStore = "https://switch.cdn.fortheusers.org/repo.json";
constexpr const char* kFile = "/config/HeliumNX/updates.json";
constexpr const char* kNew = "/switch/HeliumNX/HeliumNX.nro.new";
constexpr const char* kOld = "/switch/HeliumNX/HeliumNX.nro.old";
constexpr const char* kZips = "https://switch.cdn.fortheusers.org/zips/";
constexpr const char* kZip = "/config/HeliumNX/update.zip";  // the package of an app, while it is unpacked
constexpr uint64_t kRetryMs = 30 * 60 * 1000;

// Part of a web address: nothing that could lead elsewhere.
using File = std::unique_ptr<FILE, int (*)(FILE*)>;
File openFile(const char* path) { return {fs::openRead(path), std::fclose}; }

// The checksum of a file on the card, as hex digits. Empty if it cannot be read.
template <class Hash>
std::string sumOfFile(const char* path) {
    const File f = openFile(path);
    if (!f) return {};
    Hash h;
    std::vector<char> piece(256 * size_t(1024));
    while (!std::feof(f.get())) {
        const size_t n = std::fread(piece.data(), 1, piece.size(), f.get());
        if (std::ferror(f.get())) return {};
        h.add(piece.data(), n);
    }
    const auto sum = h.finish();
    return toHex(sum.data(), sum.size());
}

// Every .nro has this near its start.
constexpr size_t kNroHead = 0x20;
bool isNro(std::string_view d) { return d.size() >= kNroHead && d.substr(0x10, 4) == "NRO0"; }
bool isNroFile(const char* path) {
    std::string head(kNroHead, '\0');
    const File f = openFile(path);
    return f && std::fread(head.data(), 1, head.size(), f.get()) == head.size() && isNro(head);
}

// Unpacks the app out of the package on the card, right into its place.
// is: the version the new file has by its own account, still: as the old one had.
Package replaceApp(const AppUpdate& u, const std::string& root, std::string& is, bool& still) {
    const File f = openFile(kZip);
    if (!f || sumOfFile<Md5>(kZip) != u.md5) return Package::Damaged;
    const Zip zip(uint64_t(fs::fileSize(kZip)), [&f](uint64_t at, void* to, size_t size) {
        return std::fseek(f.get(), long(at), SEEK_SET) == 0 && std::fread(to, 1, size, f.get()) == size;
    });
    ZipFile app;
    if (const Package p = findApp(zip, u, app); p != Package::Ok) return p;
    bool written = true, damaged = false, older = false;
    std::string head;
    const bool ok = fs::replaceHomebrew(u.path, [&](const fs::Write& write) {
        const bool whole = zip.unpack(app, [&](const void* data, size_t size) {
            head.append(static_cast<const char*>(data), std::min(size, kNroHead - head.size()));
            return written = write(data, size);
        });
        damaged = written && (!whole || !isNro(head));
        return whole && !damaged;
    }, [&](const std::string& fresh) {
        NroMeta now, was;
        parseNroFile(fresh, now);
        parseNroFile(root + u.path, was);
        is = now.version;
        still = !is.empty() && plain(is) == plain(was.version) && plain(is) != plain(u.version);
        older = newerVersion(was.version, is);
        return !older;
    });
    return ok ? Package::Ok : older ? Package::Older : damaged ? Package::Damaged : Package::NotReplaced;
}

int64_t dayOf(int64_t t) {
    const std::time_t time = t;
    std::tm tm {};
    localtime_r(&time, &tm);
    return int64_t(tm.tm_year) * 366 + tm.tm_yday;
}

}  // namespace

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
        add(l, "signature", u.launcher.signature);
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
    return json::finish(d, YYJSON_WRITE_ALLOW_INVALID_UNICODE);
}

bool parseUpdates(std::string_view json, UpdateInfo& u) {
    const json::Doc doc(json);
    if (!yyjson_is_obj(doc.root())) return false;
    u = {};
    u.checked = yyjson_get_sint(yyjson_obj_get(doc.root(), "checked"));
    if (yyjson_val* l = yyjson_obj_get(doc.root(), "launcher")) {
        LauncherRelease r {str(l, "version"), str(l, "url"), str(l, "sha256"), yyjson_get_uint(yyjson_obj_get(l, "size")), str(l, "notes"), str(l, "signature")};
        if (isUsable(r)) u.launcher = std::move(r);
    }
    size_t i = 0, n = 0;
    yyjson_val* a = nullptr;
    yyjson_arr_foreach(yyjson_obj_get(doc.root(), "apps"), i, n, a) u.apps.push_back({str(a, "path"), str(a, "name"), str(a, "version"), str(a, "package"), str(a, "md5"), str(a, "file")});
    yyjson_arr_foreach(yyjson_obj_get(doc.root(), "done"), i, n, a) u.done[str(a, "path")] = str(a, "version");
    return true;
}

Updater::Updater(std::string sdRoot, std::string version, std::function<void()> threadSetup, const ReleaseKey& key)
    : root_(std::move(sdRoot)), version_(std::move(version)), setup_(std::move(threadSetup)), key_(key) {}

Updater::~Updater() {
    stop_ = true;
    if (worker_.joinable()) worker_.join();
}

void Updater::load() {
    std::string text;
    if (fs::readFile(kFile, text)) parseUpdates(text, info_);
    // This one runs: the one from before an update and a download that was cut off can go.
    for (const char* old : {kOld, kNew, kZip, "/switch/HeliumNX/HeliumNX.nro.new.tmp"})
        if (fs::exists(old)) fs::removeFile(old);
}

bool Updater::due(int64_t unixNow, uint64_t now) const {
    return !working() && state_ != State::Ready && !installed_ && (now >= retryAt_ || jumps_ != clockJumps()) && dayOf(unixNow) != dayOf(info_.checked);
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
    jumps_ = clockJumps();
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
        const json::Doc doc(text);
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
        if (release.status == 200 && !parseRelease(release.text(), r)) LOG("updates: the release has no file to use");
        u.launcher = std::move(r);
    }
    const auto store = net.get(kStore, "", 16 * 1024 * 1024, generation_, 0, stop_);
    if (stop_) return finish(State::Idle);
    if (store.status == 200) {
        if (std::vector<AppUpdate> found; parseStore(store.text(), apps, storeRecords(), found)) u.apps = std::move(found);
    }
    LOG("updates: GitHub %ld, store %ld, %zu apps with an update", release.status, store.status, u.apps.size());
    const bool answered = release.status != 0 && store.status != 0;
    if (answered) u.checked = unixNow;
    if (fs::makeDirs("/config/HeliumNX")) fs::writeFileAtomic(kFile, serializeUpdates(u));
    {
        const std::lock_guard lock(mutex_);
        doneInfo_ = std::move(u);
    }
    if (answered) finish(State::Idle);
    else finish(State::Failed, http::noAnswer(tr("Could not reach the internet. It tries again later.")));
}

void Updater::download() {
    if (working() || !hasLauncher()) return;
    if (!fs::exists(kOwnFile)) {
        state_ = State::Failed;
        error_ = tr("HeliumNX must be in /switch/HeliumNX/HeliumNX.nro for this.");
        return;
    }
    got_ = 0;
    total_ = info_.launcher.size;
    shownPercent_ = -1;
    doneInfo_ = info_;
    run([this, r = info_.launcher] { runDownload(r); });
    state_ = State::Downloading;
}

// Straight to the card, so that its size does not matter. GitHub sends on to where the file is.
Updater::Fetched Updater::fetch(http::Session& net, std::string url, uint64_t maxSize, const char* to) {
    if (fs::exists(to)) fs::removeFile(to);
    File f(fs::openAppend(to), std::fclose);
    if (!f) return Fetched::NotWritten;
    std::setvbuf(f.get(), nullptr, _IOFBF, 256 * size_t(1024));
    const http::Session::Sink write = [&f](const void* data, size_t n) { return std::fwrite(data, 1, n, f.get()) == n; };
    http::Response r = net.download(url, maxSize, write, generation_, 0, stop_);
    for (int hop = 0; hop < 3 && isGitHubFile(url) && r.status >= 300 && r.status < 400 && isGitHubFile(r.location); ++hop) {
        url = r.location;
        r = net.download(url, maxSize, write, generation_, 0, stop_);
    }
    bool written = std::ferror(f.get()) == 0;
    written = std::fclose(f.release()) == 0 && written;
    if (r.status == 200 && written) return Fetched::Ok;
    fs::removeFile(to);
    return written ? Fetched::NoAnswer : Fetched::NotWritten;
}

void Updater::runDownload(const LauncherRelease& r) {
    http::Session net;
    net.allowSeconds(15 * 60);
    std::string signature;
    // Small, and first: without it the rest is for nothing.
    if (r.signature.empty() || fetch(net, r.signature, 1024, kNew) != Fetched::Ok || !fs::readFile(kNew, signature, 1024) || !isSignedBy(key_, r, signature)) {
        LOG("updates: no signature that fits %s", r.version.c_str());
        if (fs::exists(kNew)) fs::removeFile(kNew);
        return finish(State::Failed, signature.empty() && !r.signature.empty() ? tr("The download did not finish. Try again.") : tr("This version is not signed by HeliumNX's maker, so it was not installed."));
    }
    net.reportTo(&got_);
    if (const Fetched got = fetch(net, r.url, r.size, kNew); got != Fetched::Ok) return finish(State::Failed, std::string(tr("The download")) + whyNot(got));
    if (fs::fileSize(kNew) != long(r.size) || !isNroFile(kNew) || sumOfFile<Sha256>(kNew) != r.sha256) {
        LOG("updates: the file is not what GitHub says it is (%ld bytes)", fs::fileSize(kNew));
        fs::removeFile(kNew);
        return finish(State::Failed, tr("The download is damaged and was thrown away. Try again."));
    }
    LOG("updates: got %s", r.version.c_str());
    finish(State::Ready);
}

void Updater::updateApp(const AppUpdate& u) {
    if (working() || state_ == State::Ready) return;
    if (!fs::canReplaceHomebrew(u.path) || !isPackageName(u.package) || u.md5.size() != 32) {
        state_ = State::Failed;
        error_ = tr("HeliumNX does not update this one.");
        return;
    }
    got_ = total_ = 0;
    shownPercent_ = -1;
    doneInfo_ = info_;
    target_ = u.path;
    run([this, u] { runApp(u); });
    state_ = State::Downloading;
}

void Updater::runApp(const AppUpdate& u) {
    Fetched got = Fetched::NotWritten;
    {
        http::Session net;
        net.allowSeconds(15 * 60);
        net.reportTo(&got_, &total_);
        if (fs::makeDirs("/config/HeliumNX")) got = fetch(net, kZips + u.package + ".zip", kMaxNro, kZip);
    }
    if (got != Fetched::Ok) return finish(State::Failed, tr("The download of ") + u.name + whyNot(got));
    std::string is;
    bool still = false;
    const Package package = replaceApp(u, root_, is, still);
    fs::removeFile(kZip);
    if (package == Package::Damaged) return finish(State::Failed, tr("The download is not what the store said it was. Look for updates again."));
    if (package == Package::MoreFiles) {
        {
            const std::lock_guard lock(mutex_);
            doneMoreFiles_ = true;
        }
        return finish(State::Failed, u.name + tr(" has more files. Press A again for the HB App Store."));
    }
    if (package == Package::NotReplaced) return finish(State::Failed, tr("Could not replace ") + u.name + tr(". The old one is still there."));
    if (still || package == Package::Older) LOG("updates: the store calls %s %s, its file says %s", u.path.c_str(), u.version.c_str(), is.c_str());
    UpdateInfo now;  // one that is older than it says is done too: not offered again
    {
        const std::lock_guard lock(mutex_);
        doneNote_ = still ? tr("The HB App Store calls it ") + u.version + tr(", but this ") + u.name + tr(" is still ") + is + "." : u.name + tr(" is up to date.");
        doneInfo_.done[u.path] = u.version;
        now = doneInfo_;
    }
    fs::writeFileAtomic(kFile, serializeUpdates(now));
    if (package == Package::Older) return finish(State::Failed, trf("The HB App Store calls it {0}, but its {1} is {2}, older than yours. Nothing changed.", u.version, u.name, is));
    finish(State::Idle);
}

bool Updater::takeUpdated(std::string& note) {
    if (updated_.empty()) return false;
    note = std::exchange(updated_, {});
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
    error_ = tr("Could not replace the file. Nothing changed.");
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
            if (!target_.empty() && state_ == State::Idle) updated_ = doneNote_;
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
