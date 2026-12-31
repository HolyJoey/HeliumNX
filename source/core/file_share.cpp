// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/file_share.hpp"

#include <fcntl.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <utility>
#include <vector>

#include "core/card_files.hpp"
#include "core/files.hpp"
#include "core/fs.hpp"
#include "core/log.hpp"

namespace ltnx {
namespace {

constexpr uint64_t kBigFile = 0xFFFFFFFFULL;  // more does not fit in one file on FAT32
constexpr uint64_t kQuietMs = 2000;
constexpr const char* kKeyFile = "/config/HeliumNX/steamgriddb.txt";  // the user's own key: never over the network
constexpr const char* kFull = "error The SD card did not take it. Is it full?";
constexpr const char* kNot = "error That cannot be changed from here.";

bool same(const std::string& a, std::string_view b) { return a.size() == b.size() && strncasecmp(a.c_str(), b.data(), b.size()) == 0; }
bool inside(const std::string& path, std::string_view folder) {
    return path.size() >= folder.size() && strncasecmp(path.c_str(), folder.data(), folder.size()) == 0 && (path.size() == folder.size() || path[folder.size()] == '/');
}
std::string real(const std::string& path) { return fs::root() + path; }
std::string folderOf(const std::string& path) { return path.substr(0, path.rfind('/')); }
std::string nameOf(const std::string& path) { return path.substr(path.rfind('/') + 1); }

// May something be made here? Not where the installed games are, nor between the parts of HeliumNX's own copies.
bool mayAdd(const std::string& path) { return !inside(path, "/Nintendo") && !inside(path, "/emuMMC") && !inside(path, "/config/HeliumNX/usb") && !same(path, kKeyFile); }
// May it be replaced, renamed or deleted? Not either what the console starts with as a whole, or what HeliumNX has open.
bool mayChange(const std::string& path) {
    for (const char* whole : {"/", "/atmosphere", "/bootloader", "/config", "/config/HeliumNX"})
        if (same(path, whole)) return false;
    return mayAdd(path) && !card::isOwnFile(path) && !same(path, log::kFile);
}

void addJson(std::string& out, std::string_view s) {
    out += '"';
    for (const char c : s) {
        if (c == '"' || c == '\\') out += '\\', out += c;
        else if (uint8_t(c) < 0x20) out += '?';
        else out += c;
    }
    out += '"';
}

}  // namespace

std::string FileShare::list(const std::string& asked) const {
    const std::string path = fs::normalize(asked), folder = path == "/" ? "" : path;
    if (path.empty() || !isDir(real(folder) + "/")) return R"({"error":"This folder is not there any more."})";
    bool ok = true;
    std::string out = "{\"items\":[";
    bool first = true;
    for (const fs::Entry& e : fs::entriesIn(real(folder) + "/", ok)) {
        const std::string at = folder + "/" + e.name;
        if (same(at, kKeyFile)) continue;
        if (!std::exchange(first, false)) out += ',';
        out += '[';
        addJson(out, e.name);
        out += (e.folder ? ",1," : ",0,") + std::to_string(e.folder ? 0 : e.size) + (mayChange(at) ? ",1]" : ",0]");
    }
    return out + "]}";
}

namespace {
constexpr size_t kMostFiles = 200'000;

// Everything in a folder, itself too. False: not all of it could be read.
bool collect(const std::string& path, size_t skip, int depth, std::vector<ZipItem>& out) {
    if (depth > 32 || out.size() > kMostFiles) return false;
    out.push_back({path, skip, 0, true});
    bool ok = true;
    for (const fs::Entry& e : fs::entriesIn(path, ok)) {
        const std::string at = path + "/" + e.name, card = at.substr(fs::root().size());
        // The user's key never leaves the console; the log and what is on its way are open.
        if (same(card, kKeyFile) || same(card, log::kFile) || inside(card, "/config/HeliumNX/usb")) continue;
        if (!e.folder) out.push_back({at, skip, e.size, false});
        else if (!collect(at, skip, depth + 1, out)) return false;
    }
    return ok;
}
}  // namespace

std::string FileShare::pack(std::string_view paths) {
    std::vector<ZipItem> items;
    while (!paths.empty()) {
        const size_t line = std::min(paths.find('\n'), paths.size());
        const std::string path = fs::normalize(paths.substr(0, line));
        paths.remove_prefix(std::min(line + 1, paths.size()));
        if (path.empty() || path == "/" || same(path, kKeyFile) || same(path, log::kFile) || inside(path, "/config/HeliumNX/usb")) return "error That cannot be downloaded.";
        const std::string at = real(path);
        const size_t skip = at.rfind('/') + 1;
        struct stat st {};
        if (stat(at.c_str(), &st) != 0) return "error It is not there any more.";
        if (!S_ISDIR(st.st_mode)) items.push_back({at, skip, uint64_t(st.st_size), false});
        else if (!collect(at, skip, 0, items)) return "error Not everything in it could be read.";
    }
    if (items.empty()) return "error That cannot be downloaded.";
    uint64_t bytes = 0;
    size_t files = 0;
    for (const ZipItem& i : items) bytes += i.size, files += !i.folder;
    packed_ = std::move(items);
    return "ok " + std::to_string(++packId_) + " " + std::to_string(bytes) + " " + std::to_string(files);
}

std::shared_ptr<ZipStream> FileShare::zip(uint32_t id, const std::string& name) {
    if (!id || id != packId_ || packed_.empty()) return nullptr;
    note("sends " + name);
    ++sending_;
    return std::make_shared<ZipStream>(packed_, [this, name](int percent) {
        if (percent >= 0 && percent < 100) return say("Sending " + name + ", " + std::to_string(percent) + "%");
        --sending_;
        say(percent == 100 ? "Sent " + name : "Stopped sending " + name);
    });
}

void FileShare::note(const std::string& what) {
    if (noted_ < 40) LOG("wifi files: %s", what.c_str());
    else if (noted_ == 40) LOG("wifi files: and more");
    ++noted_;
}

void FileShare::say(std::string text) {
    const std::scoped_lock l(mutex_);
    text_ = std::move(text);
}

std::string FileShare::begin(const Upload& u) {
    // Another page: only when the one before it has gone quiet.
    if (fd_ >= 0 && Clock::now() - heard_ < std::chrono::seconds(20)) return "error Another file is being sent.";
    drop();
    const std::string path = fs::normalize(u.path);
    if (path.empty() || path == "/" || !card::isGoodName(nameOf(path))) return "error This name cannot be used on the SD card.";
    if (!mayAdd(path)) return kNot;
    const std::string folder = folderOf(path), to = folder + "/" + card::nameOnCard(real(folder) + "/", nameOf(path));
    if (!isDir(real(folder) + "/")) return "error That folder is not there any more.";
    if (isDir(real(to))) return "error There is a folder with this name.";
    if (isFile(real(to))) {
        if (!mayChange(to)) return card::isOwnFile(to) ? "error HeliumNX is running. Update it under Settings > Updates." : kNot;
        if (!u.replace) return "exists";
    }
    if (!fs::makeDirs(folderOf(kPart))) return kFull;
    const std::string part = real(kPart);
    std::remove(part.c_str());
    const bool big = u.size >= kBigFile && createBig_ && createBig_(part);
    fd_ = ::open(part.c_str(), big ? O_WRONLY : O_WRONLY | O_CREAT | O_TRUNC, 0666);
    // The space first: a full card says so now, not after an hour.
    if (fd_ < 0 || (u.size > kSharePart && ftruncate(fd_, off_t(u.size)) != 0)) {
        drop();
        return kFull;
    }
    now_ = u;
    now_.path = to, now_.at = 0;
    busy_ = true;
    return {};
}

std::string FileShare::part(const Upload& u, std::string_view data) {
    if (u.id.empty() || u.id != now_.id) {
        if (u.at) return "error Send this file again.";
        last_ = begin(u);
        if (!last_.empty()) return last_;
    }
    if (fd_ < 0) return last_.empty() ? "error Send this file again." : last_;  // the page did not hear how it ended
    heard_ = Clock::now();
    // One that came before, or the wrong one: say where to go on.
    if (u.at == now_.at && data.size() <= now_.size - now_.at) {
        for (std::string_view rest = data; !rest.empty();) {
            const ssize_t n = ::write(fd_, rest.data(), rest.size());
            if (n <= 0) {
                drop();
                return last_ = kFull;
            }
            rest.remove_prefix(size_t(n));
        }
        now_.at += data.size();
        if (now_.at == now_.size) return finish();
    }
    say("Receiving " + nameOf(now_.path) + ", " + std::to_string(now_.size ? now_.at * 100 / now_.size : 0) + "%");
    return "ok " + std::to_string(now_.at);
}

std::string FileShare::finish() {
    const bool saved = ::close(std::exchange(fd_, -1)) == 0;
    busy_ = false;
    if (!saved || !card::putInPlace(real(kPart), real(now_.path), real(kAside))) {
        std::remove(real(kPart).c_str());
        say("Could not save " + nameOf(now_.path));
        return last_ = saved ? "error The file that is there is in use." : kFull;
    }
    note("got " + now_.path);
    say("Got " + nameOf(now_.path));
    ++changes_;
    return last_ = "done";
}

void FileShare::drop() {
    busy_ = false;
    if (fd_ < 0) return;
    ::close(std::exchange(fd_, -1));
    std::remove(real(kPart).c_str());
    last_ = "error It was stopped.";
    say("");
}

std::string FileShare::stop(const std::string& id) {
    if (fd_ >= 0 && now_.id == id) {
        note("stopped " + now_.path);
        drop();
    }
    return "done";
}

std::string FileShare::makeFolder(const std::string& asked) {
    const std::string path = fs::normalize(asked);
    if (path.empty() || path == "/" || !card::isGoodName(nameOf(path))) return "error This name cannot be used on the SD card.";
    if (isDir(real(path))) return "done";
    if (!mayAdd(path)) return kNot;
    if (mkdir(real(path).c_str(), 0777) != 0) return isFile(real(path)) ? "error There is a file with this name." : kFull;
    ++changes_;
    return "done";
}

std::string FileShare::rename(const std::string& asked, const std::string& name) {
    const std::string path = fs::normalize(asked);
    if (path.empty() || !mayChange(path)) return kNot;
    if (!card::isGoodName(name)) return "error This name cannot be used on the SD card.";
    const std::string to = folderOf(path) + "/" + name;
    if (!mayAdd(to)) return kNot;
    struct stat st {};
    if (!same(to, path) && stat(real(to).c_str(), &st) == 0) return "error There is something with this name already.";
    if (std::rename(real(path).c_str(), real(to).c_str()) != 0) return "error It did not work. Is it in use?";
    note("renamed " + path + " to " + name);
    ++changes_;
    return "done";
}

std::string FileShare::remove(const std::string& asked) {
    const std::string path = fs::normalize(asked);
    if (path.empty() || !mayChange(path)) return kNot;
    struct stat st {};
    if (stat(real(path).c_str(), &st) != 0) return "error It is not there any more.";
    note("deletes " + path + (S_ISDIR(st.st_mode) ? ", a folder" : ""));
    const bool all = card::removeTree(real(path));
    ++changes_;
    return all ? "done" : "error Not everything could be deleted. Is it in use?";
}

bool FileShare::give(const std::string& asked, std::string& realPath, std::string& data, std::string& name) {
    const std::string path = fs::normalize(asked);
    if (path.empty() || same(path, kKeyFile)) return false;
    name = nameOf(path);
    if (same(path, log::kFile)) {
        log::close();
        const bool ok = fs::readFile(log::kFile, data, 1024 * 1024);
        log::open();
        return ok && !data.empty();
    }
    realPath = real(path);
    return isFile(realPath);
}

bool FileShare::poll(uint64_t now) {
    if (const uint32_t n = changes_; n != seen_ || busy_) {
        if (n != seen_) waiting_ = true;
        seen_ = n;
        changedAt_ = now;
    } else if (waiting_ && now - changedAt_ > kQuietMs) {
        waiting_ = false, changed_ = true;
    }
    std::string t = text();
    if (t == shown_) return false;
    shown_ = std::move(t);
    return true;
}

std::string FileShare::text() const {
    const std::scoped_lock l(mutex_);
    return text_;
}

bool FileShare::takeChanged() { return std::exchange(changed_, false); }

}  // namespace ltnx
