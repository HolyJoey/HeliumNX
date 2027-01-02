// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/fs.hpp"
#include "core/i18n.hpp"

#include <dirent.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#ifdef __SWITCH__
#include <switch.h>
#endif

#include "core/log.hpp"
#include "core/text.hpp"

namespace ltnx::fs {
namespace {

std::string g_root;

constexpr std::string_view kAllowedRoots[] = {
    "/switch/heliumnx",
    "/config/heliumnx",
};

// Never written to, whatever the allow list says. Kept as a second check so a
// future change to kAllowedRoots cannot open these up by accident.
constexpr std::string_view kDenied[] = {
    "/atmosphere",
    "/hbmenu.nro",
    "/bootloader",
    "/switch/cardsnx",
    "/switch/switchu",
    "/config/cardsnx",
    "/config/switchu",
};

// True if p equals dir or lies inside it. Both lowercase and normalized.
bool within(std::string_view p, std::string_view dir) {
    if (p.size() < dir.size() || p.substr(0, dir.size()) != dir) return false;
    return p.size() == dir.size() || p[dir.size()] == '/';
}

bool denied(std::string_view lowerPath) {
    for (auto d : kDenied)
        if (within(lowerPath, d)) return true;
    return false;
}

std::string real(std::string_view normalized) { return g_root + std::string(normalized); }

bool refuse(const char* what, std::string_view path) {
    LOG("fs: refused %s of '%.*s'", what, int(path.size()), path.data());
    return false;
}

}  // namespace

std::string normalize(std::string_view path) {
    if (path.size() >= 5 && lower(path.substr(0, 5)) == "sdmc:") path.remove_prefix(5);
    if (path.empty() || path[0] != '/') return {};

    std::string out;
    size_t i = 0;
    while (i < path.size()) {
        while (i < path.size() && path[i] == '/') ++i;
        size_t j = i;
        while (j < path.size() && path[j] != '/') ++j;
        std::string_view part = path.substr(i, j - i);
        i = j;
        if (part.empty() || part == ".") continue;
        if (part == "..") return {};
        for (char c : part)
            if (static_cast<unsigned char>(c) < 0x20 || c == '\\' || c == ':') return {};
        if (part.back() == '.' || part.back() == ' ') return {};
        out += '/';
        out += part;
    }
    return out.empty() ? "/" : out;
}

bool isWriteAllowed(std::string_view path) {
    std::string n = normalize(path);
    if (n.empty()) return false;
    std::string l = lower(n);
    if (denied(l)) return false;
    for (auto root : kAllowedRoots)
        if (l.size() > root.size() && within(l, root)) return true;  // inside, not the root itself
    return false;
}

bool isMkdirAllowed(std::string_view path) {
    std::string n = normalize(path);
    if (n.empty()) return false;
    std::string l = lower(n);
    if (denied(l)) return false;
    if (l == "/config" || l == "/switch") return true;
    for (auto root : kAllowedRoots)
        if (within(l, root)) return true;
    return false;
}

const std::string& root() { return g_root; }
void setRoot(std::string root) { g_root = std::move(root); }

bool makeDirs(std::string_view dir) {
    std::string n = normalize(dir);
    if (n.empty() || !isMkdirAllowed(n)) return refuse("mkdir", dir);
    for (size_t pos = 1; pos <= n.size(); ++pos) {
        if (pos != n.size() && n[pos] != '/') continue;
        std::string part = n.substr(0, pos);
        if (!isMkdirAllowed(part)) return refuse("mkdir", part);
        std::string r = real(part);
        struct stat st {};
        if (stat(r.c_str(), &st) == 0) {
            if (!S_ISDIR(st.st_mode)) return false;
            continue;
        }
        if (mkdir(r.c_str(), 0777) != 0 && errno != EEXIST) return false;
    }
    return true;
}

FILE* openAppend(std::string_view path) {
    if (!isWriteAllowed(path)) {
        refuse("append", path);
        return nullptr;
    }
    return std::fopen(real(normalize(path)).c_str(), "ab");
}

namespace {
std::atomic<SaveTrouble> g_trouble {SaveTrouble::None};  // files are saved on worker threads too

// Always false. The Switch gives the same error for most things, so the free space says whether the card is full.
bool notSaved(const std::string& path, size_t size, int why) {
    constexpr uint64_t kCluster = 256 * uint64_t(1024);  // a file takes whole clusters
    struct statvfs v {};
    const bool full = why == ENOSPC || (statvfs(real("/").c_str(), &v) == 0 && uint64_t(v.f_bavail) * v.f_frsize < size + kCluster);
    LOG("fs: could not save %s (%zu bytes): %s", path.c_str(), size, full ? "the SD card is full" : std::strerror(why));
    g_trouble = full ? SaveTrouble::CardFull : SaveTrouble::Other;
    return false;
}
}  // namespace

bool writeFileAtomic(std::string_view path, std::string_view data) {
    if (!isWriteAllowed(path)) return refuse("write", path);
    std::string dest = normalize(path);
    std::string tmp = dest + ".tmp";
    if (!isWriteAllowed(tmp)) return refuse("write", tmp);

    FILE* f = std::fopen(real(tmp).c_str(), "wb");
    if (!f) return notSaved(dest, data.size(), errno);
    bool ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
    int why = ok ? 0 : errno;
    if (std::fclose(f) != 0) {
        if (ok) why = errno;
        ok = false;
    }
    if (!ok) {
        std::remove(real(tmp).c_str());  // the file from before stays
        return notSaved(dest, data.size(), why);
    }
    // The Switch's FS will not rename over an existing file, so remove it first.
    // A crash between the two steps leaves "<name>.tmp" holding the new data:
    // loaders fall back to it when <name> is missing.
    if (std::rename(real(tmp).c_str(), real(dest).c_str()) == 0) return true;
    std::remove(real(dest).c_str());
    return std::rename(real(tmp).c_str(), real(dest).c_str()) == 0 || notSaved(dest, data.size(), errno);
}

SaveTrouble takeSaveTrouble() { return g_trouble.exchange(SaveTrouble::None); }

bool renameFile(std::string_view from, std::string_view to) {
    if (!isWriteAllowed(from)) return refuse("rename", from);
    if (!isWriteAllowed(to)) return refuse("rename", to);
    const std::string f = real(normalize(from)), t = real(normalize(to));
    struct stat st {};
    if (stat(f.c_str(), &st) != 0) return false;  // what is at `to` stays then
    std::remove(t.c_str());
    return std::rename(f.c_str(), t.c_str()) == 0;
}

bool removeFile(std::string_view path) {
    if (!isWriteAllowed(path)) return refuse("remove", path);
    return std::remove(real(normalize(path)).c_str()) == 0;
}

namespace {
// Size and FNV-1a: enough to tell our file from another program's.
std::string fingerprint(std::string_view data) {
    uint64_t h = 0xcbf29ce484222325ULL;
    for (char c : data) h = (h ^ static_cast<unsigned char>(c)) * 0x100000001b3ULL;
    char buf[48];
    std::snprintf(buf, sizeof buf, "%zu %016llx", data.size(), static_cast<unsigned long long>(h));
    return buf;
}

struct OverridePaths {
    std::string dir, nsp, loose;  // under /atmosphere, real paths
    std::string cfg, staged;      // SD paths under /config/HeliumNX/launch
};

// Applications (01...) and forwarders (05...) only: never a system program.
bool overridePaths(uint64_t id, OverridePaths& p) {
    const bool app = (id >> 56) == 0x01 && id >= 0x0100000000010000ULL;
    if (!app && (id >> 56) != 0x05) return false;
    char upper[17], low[17];
    std::snprintf(upper, sizeof upper, "%016llX", static_cast<unsigned long long>(id));
    std::snprintf(low, sizeof low, "%016llx", static_cast<unsigned long long>(id));
    p.dir = g_root + "/atmosphere/contents/" + upper;
    p.nsp = p.dir + "/exefs.nsp";
    p.loose = p.dir + "/exefs";
    p.cfg = std::string("/config/HeliumNX/launch/") + low + ".cfg";
    p.staged = std::string("/config/HeliumNX/launch/") + low + ".nsp";
    return true;
}

// A clean Atmosphere comes without the contents folder. Made only beside an
// /atmosphere that is there, and only for the files that are allowed in it.
bool haveContents() {
    struct stat st {};
    if (stat((g_root + "/atmosphere").c_str(), &st) != 0 || !S_ISDIR(st.st_mode)) return false;
    const std::string contents = g_root + "/atmosphere/contents";
    if (mkdir(contents.c_str(), 0777) == 0) LOG("fs: made the empty folder /atmosphere/contents");
    return stat(contents.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

bool there(const std::string& realPath) {
    struct stat st {};
    return stat(realPath.c_str(), &st) == 0 || errno != ENOENT;  // on an odd error, assume it is there
}
}  // namespace

bool readNpdm(std::string_view d, int& cores, int& addressSpace) {
    auto u32 = [&](size_t at, uint32_t& v) {
        if (at > d.size() || d.size() - at < 4) return false;
        const auto* b = reinterpret_cast<const unsigned char*>(d.data() + at);
        v = b[0] | b[1] << 8 | b[2] << 16 | uint32_t(b[3]) << 24;
        return true;
    };
    uint32_t flags = 0, aci0 = 0, caps = 0, size = 0;
    if (d.substr(0, 4) != "META" || !u32(0x0C, flags) || !u32(0x70, aci0) || !u32(size_t(aci0) + 0x30, caps) ||
        !u32(size_t(aci0) + 0x34, size))
        return false;
    static constexpr int kSpaces[8] = {32, 36, 32, 39, 0, 0, 0, 0};
    addressSpace = kSpaces[(flags & 0xFF) >> 1 & 7];
    for (uint32_t i = 0; i + 4 <= size; i += 4) {
        uint32_t cap = 0;
        if (!u32(size_t(aci0) + caps + i, cap)) return false;
        if ((cap & 0xF) != 0x7) continue;  // thread info: priorities, then lowest and highest core
        cores = int(cap >> 24) + 1;
        return addressSpace != 0;
    }
    return false;
}

namespace {
// Beside the cfg: what the exefs.nsp that was put there looks like.
std::string launchMark(const OverridePaths& p) { return p.cfg.substr(0, p.cfg.size() - 4) + ".mark"; }
}  // namespace

bool canHostLaunch(uint64_t programId, int cores, int addressSpace) {
    OverridePaths p;
    if (!overridePaths(programId, p) || there(p.nsp)) return false;
    if (!there(p.loose)) return true;
    DIR* d = opendir(p.loose.c_str());
    if (!d) return false;
    bool npdm = false, other = false;
    while (dirent* e = readdir(d)) {
        const std::string n = lower(e->d_name);
        if (n == "main.npdm") npdm = true;
        else if (n != "." && n != "..") other = true;
    }
    closedir(d);
    if (other) return false;
    if (!npdm) return true;
    std::string data;
    int c = 0, as = 0;
    return readFile(p.loose.substr(g_root.size()) + "/main.npdm", data, 1 << 20) &&
           readNpdm(data, c, as) && c == cores && as == addressSpace;
}

bool stageLaunchOverride(uint64_t programId, int cores, int addressSpace, std::string_view nsp, std::string_view cfg,
                         std::string& error) {
    OverridePaths p;
    if (!overridePaths(programId, p)) {
        error = tr("It can only start in a game or forwarder.");
        return refuse("launch override", "a system program");
    }
    if (!canHostLaunch(programId, cores, addressSpace)) {
        error = tr("The app to start it in has a code mod (exefs).");
        LOG("fs: %s has an exefs mod, left alone", p.dir.c_str());
        return false;
    }
    error = tr("Could not write the launch files to the SD card.");
    if (!makeDirs("/config/HeliumNX/launch") || !writeFileAtomic(launchMark(p), fingerprint(nsp)) || !writeFileAtomic(p.staged, nsp) || !writeFileAtomic(p.cfg, cfg)) {
        removeFile(p.cfg);
        removeFile(p.staged);
        return false;
    }
    error.clear();
    return true;
}

bool publishLaunchOverride(uint64_t programId, int cores, int addressSpace) {
    OverridePaths p;
    if (!overridePaths(programId, p) || !exists(p.cfg) || !exists(p.staged)) return false;
    if (!canHostLaunch(programId, cores, addressSpace)) {
        removeFile(p.cfg);
        removeFile(p.staged);
        return false;
    }
    if (!haveContents() || (mkdir(p.dir.c_str(), 0777) != 0 && errno != EEXIST) ||
        std::rename(real(p.staged).c_str(), p.nsp.c_str()) != 0) {
        removeFile(p.cfg);
        removeFile(p.staged);
        rmdir(p.dir.c_str());  // only if empty
        return false;
    }
    return true;
}

bool removeLaunchOverride(uint64_t programId) {
    OverridePaths p;
    if (!overridePaths(programId, p) || !exists(p.cfg)) return false;
    if (exists(p.staged)) {  // never published: an exefs.nsp there is not ours
        const bool ok = removeFile(p.cfg);
        return removeFile(p.staged) && ok;
    }
    // The override first: the cfg is what says it is ours.
    if (there(p.nsp)) {
        std::string mark, now;
        const bool marked = readFile(launchMark(p), mark, 256);
        if (marked && !readFile(p.nsp.substr(g_root.size()), now)) return false;  // try again next time
        if (marked && mark != fingerprint(now)) LOG("fs: %s is not ours any more, left alone", p.nsp.c_str());
        else if (std::remove(p.nsp.c_str()) != 0) return false;
    }
    rmdir(p.dir.c_str());  // only if empty
    if (exists(launchMark(p))) removeFile(launchMark(p));
    return removeFile(p.cfg);
}

namespace {
std::string gameRecord(const OverridePaths& p) { return p.cfg.substr(0, p.cfg.size() - 4) + ".npdm"; }
}  // namespace

bool canPlaceGameSettings(uint64_t programId) {
    OverridePaths p;
    return overridePaths(programId, p) && !there(p.nsp) && !there(p.loose + "/main.npdm");
}

bool placeGameSettings(uint64_t programId, std::string_view npdm, std::string& error) {
    OverridePaths p;
    if (!overridePaths(programId, p)) {
        error = tr("Only installed games can start with other settings.");
        return refuse("game settings", "a system program");
    }
    if (!canPlaceGameSettings(programId)) {
        error = tr("This game has a mod with its own settings. HeliumNX leaves that alone.");
        return false;
    }
    error = tr("Could not write the launch files to the SD card.");
    const std::string record = gameRecord(p);
    if (!haveContents()) return false;
    // The record first: from here on a crash is cleaned up at the next start.
    if (!makeDirs("/config/HeliumNX/launch") || !writeFileAtomic(record, npdm) || !writeFileAtomic(p.staged, npdm)) {
        removeFile(record);
        removeFile(p.staged);
        return false;
    }
    if ((mkdir(p.dir.c_str(), 0777) != 0 && errno != EEXIST) || (mkdir(p.loose.c_str(), 0777) != 0 && errno != EEXIST) ||
        std::rename(real(p.staged).c_str(), (p.loose + "/main.npdm").c_str()) != 0) {
        removeFile(p.staged);
        removeGameSettings(programId);
        return false;
    }
    error.clear();
    return true;
}

bool removeGameSettings(uint64_t programId) {
    OverridePaths p;
    std::string ours, now;
    if (!overridePaths(programId, p) || !readFile(gameRecord(p), ours, 1 << 20)) return false;
    const std::string file = p.loose + "/main.npdm";
    if (there(file)) {
        if (!readFile(file.substr(g_root.size()), now, 1 << 20)) return false;
        if (now == ours && std::remove(file.c_str()) != 0) return false;
        if (now != ours) LOG("fs: %s is not ours any more, left alone", file.c_str());
    }
    if (exists(p.staged) && !exists(p.cfg)) removeFile(p.staged);  // stopped halfway
    rmdir(p.loose.c_str());  // both only if empty
    rmdir(p.dir.c_str());
    return removeFile(gameRecord(p));
}

int cleanLaunchOverrides() {
    std::vector<uint64_t> ids, games;
    if (DIR* d = opendir(real("/config/HeliumNX/launch").c_str())) {
        while (dirent* e = readdir(d)) {
            const std::string n = e->d_name;
            if (n.find_first_not_of("0123456789abcdefABCDEF") != 16) continue;
            const std::string kind = lower(n.substr(16));
            if (kind != ".cfg" && kind != ".npdm") continue;
            (kind == ".cfg" ? ids : games).push_back(std::strtoull(n.substr(0, 16).c_str(), nullptr, 16));
        }
        closedir(d);
    }
    for (uint64_t id : ids)
        LOG("fs: launch override of %016llx left over, %s", static_cast<unsigned long long>(id),
            removeLaunchOverride(id) ? "removed" : "could not remove it");
    for (uint64_t id : games)
        LOG("fs: settings of game %016llx left over, %s", static_cast<unsigned long long>(id),
            removeGameSettings(id) ? "removed" : "could not remove them");
    return int(ids.size() + games.size());
}

namespace {
// Real paths under /atmosphere; SD paths under /config/HeliumNX/home. The loader
// (third_party/sphaira/hbl) uses the same names for its rescue.
constexpr std::string_view kHomeKept = "/config/HeliumNX/home/previous.nsp";
constexpr std::string_view kHomeKeptLoose = "/config/HeliumNX/home/previous-exefs";
constexpr std::string_view kHomeStaged = "/config/HeliumNX/home/staged.nsp";
constexpr std::string_view kHomeRecord = "/config/HeliumNX/home/installed.txt";
std::string homeDir() { return g_root + "/atmosphere/contents/0100000000001000"; }
std::string homeNsp() { return homeDir() + "/exefs.nsp"; }
std::string homeLoose() { return homeDir() + "/exefs"; }

// A kept file from an earlier time (another HOME menu was put there by hand since):
// never thrown away, only given a free name.
bool setAside(std::string_view kept) {
    if (!exists(kept)) return true;
    for (int i = 1; i < 100; ++i) {
        const std::string to = std::string(kept) + "." + std::to_string(i);
        if (!exists(to)) return std::rename(real(kept).c_str(), real(to).c_str()) == 0;
    }
    return false;
}

// Puts what was kept back in its place. Only where nothing is.
bool putBackHome() {
    bool ok = true;
    if (exists(kHomeKept)) ok = !there(homeNsp()) && std::rename(real(kHomeKept).c_str(), homeNsp().c_str()) == 0;
    if (exists(kHomeKeptLoose)) ok = !there(homeLoose()) && std::rename(real(kHomeKeptLoose).c_str(), homeLoose().c_str()) == 0 && ok;
    return ok;
}
}  // namespace

bool isHomeMenuOn() {
    std::string record, nsp;
    return readFile(kHomeRecord, record, 256) && readFile("/atmosphere/contents/0100000000001000/exefs.nsp", nsp) && record == fingerprint(nsp);
}

bool installHomeMenu(std::string_view nsp, std::string& error) {
    if (isHomeMenuOn()) return true;
    if (!haveContents()) {
        error = tr("There is no /atmosphere folder on the SD card.");
        return false;
    }
    error = tr("Could not write to the SD card. Nothing was changed.");
    std::string check;
    if (nsp.empty() || !makeDirs("/config/HeliumNX/home") || !setAside(kHomeKept) || !setAside(kHomeKeptLoose) ||
        !writeFileAtomic(kHomeStaged, nsp) || !readFile(kHomeStaged, check) || check != nsp ||
        !writeFileAtomic(kHomeRecord, fingerprint(nsp))) {
        removeFile(kHomeStaged);
        removeFile(kHomeRecord);
        return false;
    }
    // From here on repairHomeMenu() can finish the job after a power cut.
    const bool made = mkdir(homeDir().c_str(), 0777) == 0;
    bool ok = made || errno == EEXIST;
    if (ok && there(homeNsp())) ok = std::rename(homeNsp().c_str(), real(kHomeKept).c_str()) == 0;
    if (ok && there(homeLoose())) ok = std::rename(homeLoose().c_str(), real(kHomeKeptLoose).c_str()) == 0;
    ok = ok && std::rename(real(kHomeStaged).c_str(), homeNsp().c_str()) == 0;
    if (!ok) {
        const bool back = putBackHome();
        if (made) rmdir(homeDir().c_str());
        removeFile(kHomeStaged);
        if (back) removeFile(kHomeRecord);
        else error = tr("It failed halfway. Your old HOME menu is in /config/HeliumNX/home.");
        LOG("fs: HOME menu not installed: %s", error.c_str());
        return false;
    }
    if (exists("/config/HeliumNX/home/tries")) removeFile("/config/HeliumNX/home/tries");
    LOG("fs: HeliumNX is the HOME menu from the next start%s", exists(kHomeKept) || exists(kHomeKeptLoose) ? ", the old one is kept" : "");
    error.clear();
    return true;
}

bool removeHomeMenu(std::string& error) {
    if (!isHomeMenuOn()) {
        error = tr("HeliumNX is not the HOME menu now. Nothing was changed.");
        return false;
    }
    if (std::remove(homeNsp().c_str()) != 0) {
        error = tr("Could not remove it from the SD card. Nothing was changed.");
        return false;
    }
    if (!putBackHome()) {
        error = tr("The old HOME menu could not be put back. It is in /config/HeliumNX/home.");
        LOG("fs: %s", error.c_str());
        return false;
    }
    rmdir(homeDir().c_str());  // only if empty
    removeFile(kHomeRecord);
    LOG("fs: the old HOME menu is back from the next start");
    return true;
}

bool repairHomeMenu() {
    if (!exists(kHomeRecord) || there(homeNsp())) return false;
    const bool kept = exists(kHomeKept) || exists(kHomeKeptLoose);
    if (!putBackHome()) return false;
    if (exists(kHomeStaged)) removeFile(kHomeStaged);
    removeFile(kHomeRecord);
    if (kept) LOG("fs: a HOME menu change was interrupted: the old one is back");
    return kept;
}

namespace {
constexpr std::string_view kAmsSettings = "/atmosphere/config/system_settings.ini";
constexpr std::string_view kAmsStaged = "/config/HeliumNX/atmosphere/system_settings.new";
constexpr std::string_view kAmsBefore = "/config/HeliumNX/atmosphere/system_settings.before.ini";
constexpr std::string_view kAmsOriginal = "/config/HeliumNX/atmosphere/system_settings.original.ini";  // from before the first change; never replaced
constexpr std::string_view kUsb3Key = "usb30_force_enabled";
constexpr size_t kAmsMaxSize = 256 * size_t(1024);

// Calls f(start, end, value) for every usb30_force_enabled line under [usb]; end is
// before the line break. Returns where the last [usb] line ends (npos: there is none).
template <typename F>
size_t eachUsb3Line(std::string_view text, F f) {
    size_t header = std::string_view::npos;
    bool usb = false;
    for (size_t at = text.substr(0, 3) == "\xEF\xBB\xBF" ? 3 : 0; at < text.size();) {
        const size_t nl = std::min(text.find('\n', at), text.size());
        const std::string_view line = trim(text.substr(at, nl - at));
        if (!line.empty() && line[0] == '[') {
            usb = line.substr(0, line.find(']')) == "[usb";
            if (usb) header = std::min(nl + 1, text.size());
        } else if (const size_t eq = line.find('='); usb && eq != std::string_view::npos && trim(line.substr(0, eq)) == kUsb3Key) {
            f(at, nl > at && text[nl - 1] == '\r' ? nl - 1 : nl, trim(line.substr(eq + 1)));
        }
        at = nl + 1;
    }
    return header;
}
}  // namespace

std::string withUsb3(std::string_view text, bool on) {
    const std::string line = std::string(kUsb3Key) + (on ? " = u8!0x1" : " = u8!0x0");
    const std::string_view br = text.find("\r\n") != std::string_view::npos ? "\r\n" : "\n";
    std::string out;
    size_t copied = 0;
    const size_t header = eachUsb3Line(text, [&](size_t start, size_t end, std::string_view) {
        out.append(text.substr(copied, start - copied)).append(line);
        copied = end;
    });
    if (copied > 0) return out.append(text.substr(copied));
    const size_t at = std::min(header, text.size());
    out = text.substr(0, at);
    if (!out.empty() && out.back() != '\n') out += br;
    if (header == std::string_view::npos) out.append("[usb]").append(br);
    return out.append(line).append(br).append(text.substr(at));
}

bool readUsb3(bool& on) {
    std::string text;
    bool found = false;
    if (!readFile(kAmsSettings, text, kAmsMaxSize)) return false;
    eachUsb3Line(text, [&](size_t, size_t, std::string_view value) {
        found = true;  // the last one counts
        const size_t bang = value.find('!');
        on = bang != std::string_view::npos && std::strtoul(std::string(value.substr(bang + 1)).c_str(), nullptr, 0) != 0;
    });
    return found;
}

bool setUsb3(bool on, std::string& error) {
    const std::string dir = g_root + "/atmosphere", file = real(kAmsSettings);
    if (!exists("/atmosphere")) {
        error = tr("There is no /atmosphere folder on the SD card.");
        return false;
    }
    std::string before, check;
    const bool had = there(file);
    if (had && !readFile(kAmsSettings, before, kAmsMaxSize)) {
        error = tr("Could not read Atmosph\xC3\xA8re's settings file. Nothing was changed.");
        return false;
    }
    const std::string after = withUsb3(before, on);
    if (had && after == before) return true;
    error = tr("Could not write to the SD card. Nothing was changed.");
    if (!makeDirs("/config/HeliumNX/atmosphere") || (had && !writeFileAtomic(kAmsBefore, before)) ||
        (had && !exists(kAmsOriginal) && !writeFileAtomic(kAmsOriginal, before)) ||
        !writeFileAtomic(kAmsStaged, after) || !readFile(kAmsStaged, check, kAmsMaxSize + 256) || check != after) {
        removeFile(kAmsStaged);
        return false;
    }
    if (!had) mkdir((dir + "/config").c_str(), 0777);
    // The Switch does not rename over a file. Cut off between these two: repairUsb3().
    if (had && std::remove(file.c_str()) != 0) {
        removeFile(kAmsStaged);
        return false;
    }
    if (std::rename(real(kAmsStaged).c_str(), file.c_str()) != 0) {
        if (had) error = tr("It failed halfway. Open HeliumNX again to finish it.");
        else removeFile(kAmsStaged);
        LOG("fs: USB 3 not changed: %s", error.c_str());
        return false;
    }
    error.clear();
    LOG("fs: USB 3 %s from the next start", on ? "on" : "off");
    return true;
}

bool repairUsb3() {
    if (!exists(kAmsStaged)) return false;
    const std::string file = real(kAmsSettings);
    // The file is still there: the change never began. No copy from before: there was no file.
    if (there(file) || !exists(kAmsBefore)) {
        removeFile(kAmsStaged);
        return false;
    }
    const bool ok = std::rename(real(kAmsStaged).c_str(), file.c_str()) == 0;
    LOG("fs: Atmosphere's settings file was missing after a change that was cut off: %s", ok ? "put back" : "could not put it back");
    return ok;
}

namespace {
constexpr const char* kReplacing = "/config/HeliumNX/replacing.txt";  // holds the path while it goes on
}  // namespace

bool canReplaceHomebrew(std::string_view path) {
    const std::string n = normalize(path), l = lower(n);
    if (!l.starts_with("/switch/") || !l.ends_with(".nro") || denied(l) || within(l, "/switch/heliumnx")) return false;
    struct stat st {};
    return stat(real(n).c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

namespace {
// Adds to a checksum: whether the card gives back what was written (FNV-1a).
uint64_t sumOf(const void* data, size_t size, uint64_t sum) {
    const auto* p = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < size; ++i) sum = (sum ^ p[i]) * 1099511628211ULL;
    return sum;
}
constexpr uint64_t kNoSum = 14695981039346656037ULL;

bool writeChecked(const std::string& realPath, const std::function<bool(const Write&)>& fill) {
    FILE* f = std::fopen(realPath.c_str(), "wb");
    if (!f) return false;
    uint64_t sum = kNoSum, size = 0;
    bool ok = fill([&](const void* data, size_t n) {
        sum = sumOf(data, n, sum), size += n;
        return std::fwrite(data, 1, n, f) == n;
    });
    ok = std::fclose(f) == 0 && ok;
    f = ok ? std::fopen(realPath.c_str(), "rb") : nullptr;
    if (!f) return false;
    std::vector<char> piece(256 * size_t(1024));
    uint64_t back = kNoSum;
    while (size > 0) {
        const auto n = size_t(std::min<uint64_t>(size, piece.size()));
        if (std::fread(piece.data(), 1, n, f) != n) break;
        back = sumOf(piece.data(), n, back), size -= n;
    }
    std::fclose(f);
    return size == 0 && back == sum;
}
}  // namespace

bool replaceHomebrew(std::string_view path, const std::function<bool(const Write&)>& fill, const std::function<bool(const std::string&)>& good) {
    if (!canReplaceHomebrew(path)) return refuse("replace", path);
    repairHomebrew();
    if (exists(kReplacing)) return false;  // an app from before still waits for its old file
    const std::string n = normalize(path), file = real(n), fresh = file + ".new", old = file + ".old";
    struct stat st {};
    if (stat(fresh.c_str(), &st) == 0 || stat(old.c_str(), &st) == 0) return refuse("replace (a .new or .old of someone else is there)", path);
    if (!makeDirs("/config/HeliumNX") || !writeFileAtomic(kReplacing, n)) return false;
    bool ok = writeChecked(fresh, fill) && (!good || good(fresh)) && std::rename(file.c_str(), old.c_str()) == 0;
    // Cut off here: repairHomebrew() puts the old one back.
    if (ok && std::rename(fresh.c_str(), file.c_str()) != 0) {
        std::rename(old.c_str(), file.c_str());
        ok = false;
    }
    std::remove((ok ? old : fresh).c_str());
    if (stat(file.c_str(), &st) == 0) removeFile(kReplacing);
    LOG("fs: %s %s", ok ? "replaced" : "could not replace", n.c_str());
    return ok;
}

#ifdef __SWITCH__
// The console gives names and sizes together. stat() would open every file: seconds for a port with thousands.
std::vector<Entry> entriesIn(const std::string& realFolder, bool& ok) {
    std::vector<Entry> out;
    FsFileSystem* card = fsdevGetDeviceFileSystem("sdmc");
    const std::string path = realFolder.starts_with("sdmc:") ? realFolder.substr(5) : realFolder;
    FsDir dir;
    if (!card || path.size() >= FS_MAX_PATH) return ok = false, out;
    char full[FS_MAX_PATH] = {};
    std::memcpy(full, path.data(), path.size());
    if (R_FAILED(fsFsOpenDirectory(card, full, FsDirOpenMode_ReadDirs | FsDirOpenMode_ReadFiles, &dir))) return ok = false, out;
    std::vector<FsDirectoryEntry> some(32);
    for (s64 n = 0;;) {
        if (R_FAILED(fsDirRead(&dir, &n, some.size(), some.data()))) ok = false, n = 0;
        if (n <= 0) break;
        for (s64 i = 0; i < n; ++i) {
            const FsDirectoryEntry& e = some[size_t(i)];
            out.push_back({e.name, e.type == FsDirEntryType_Dir, e.type == FsDirEntryType_Dir ? 0 : uint64_t(e.file_size)});
        }
    }
    fsDirClose(&dir);
    return out;
}
#else
std::vector<Entry> entriesIn(const std::string& realFolder, bool& ok) {
    std::vector<Entry> out;
    DIR* d = opendir(realFolder.c_str());
    if (!d) return ok = false, out;
    while (const dirent* e = readdir(d)) {
        const std::string name = e->d_name;
        struct stat st {};
        if (name == "." || name == "..") continue;
        if (lstat(join(realFolder, name).c_str(), &st) != 0) ok = false;
        else out.push_back({name, S_ISDIR(st.st_mode), uint64_t(st.st_size)});
    }
    closedir(d);
    return out;
}
#endif

namespace {
constexpr int kDeepest = 32;

// below: of the folder that was asked for, "" or "sub/".
void lookIn(const std::string& realFolder, const std::string& below, const std::string& nroName, int depth, const std::atomic<bool>& stop, FolderFacts& out) {
    if (depth > kDeepest || stop) {
        out.known = false;
        return;
    }
    for (const Entry& e : entriesIn(realFolder, out.known)) {
        if (e.folder) {
            lookIn(join(realFolder, e.name), below + e.name + "/", nroName, depth + 1, stop, out);
            continue;
        }
        const std::string low = lower(e.name);
        ++out.files, out.bytes += e.size;
        if (low == "heliumnx.nro") out.own = true;
        if (low.ends_with(".nro") && !(below.empty() && low == nroName)) out.apps.push_back(below + e.name);
    }
}

// Everything in it but `keep`, and the folder itself when that leaves it empty.
bool clearFolder(const std::string& realFolder, const std::string& keep, int depth, std::atomic<int>& gone) {
    if (depth > kDeepest) return false;
    bool ok = true;
    for (const Entry& e : entriesIn(realFolder, ok)) {
        const std::string path = join(realFolder, e.name);
        if (lower(path) == keep) continue;
        if (e.folder) ok = clearFolder(path, {}, depth + 1, gone) && ok;
        else if (std::remove(path.c_str()) == 0) ++gone;
        else ok = false;
    }
    return ok && (!keep.empty() || rmdir(realFolder.c_str()) == 0);
}
}  // namespace

bool canDeleteHomebrew(std::string_view path) { return canReplaceHomebrew(path) && !lower(path).ends_with("/heliumnx.nro"); }

std::string homebrewFolder(std::string_view path) {
    const std::string n = normalize(path);
    if (!canDeleteHomebrew(n)) return {};
    std::string folder = n.substr(0, n.rfind('/'));
    return lower(folder).starts_with("/switch/") ? folder : std::string();
}

FolderFacts lookInFolder(std::string_view folder, std::string_view nroPath, const std::atomic<bool>& stop) {
    FolderFacts out;
    out.known = true;
    const std::string nro = lower(normalize(nroPath));
    lookIn(real(normalize(folder)), {}, nro.substr(nro.rfind('/') + 1), 0, stop, out);
    return out;
}

bool deleteHomebrew(std::string_view path, bool withFolder, std::atomic<int>& gone) {
    const std::string n = normalize(path), folder = withFolder ? homebrewFolder(n) : std::string();
    if (!canDeleteHomebrew(n) || (withFolder && folder.empty())) return refuse("delete", path);
    if (withFolder) {
        const std::atomic<bool> stop {false};
        const FolderFacts facts = lookInFolder(folder, n, stop);  // once more: this is what goes now
        if (!facts.known || facts.own) return refuse("delete (not all of it is known, or HeliumNX is in it)", folder);
    }
    bool ok = !withFolder || clearFolder(real(folder), lower(real(n)), 0, gone);
    if (ok && std::remove(real(n).c_str()) == 0) ++gone;
    else ok = false;
    if (ok && withFolder) ok = rmdir(real(folder).c_str()) == 0;
    LOG("fs: %s %s, %d files gone", ok ? "deleted" : "could not delete all of", withFolder ? folder.c_str() : n.c_str(), gone.load());
    return ok;
}

bool repairHomebrew() {
    std::string path;
    if (!readFile(kReplacing, path, 1024)) return false;
    const std::string n = normalize(path), l = lower(n);
    if (l.starts_with("/switch/") && l.ends_with(".nro") && !denied(l) && !within(l, "/switch/heliumnx")) {
        const std::string file = real(n);
        struct stat st {};
        if (stat(file.c_str(), &st) != 0 && std::rename((file + ".old").c_str(), file.c_str()) != 0) return false;  // try again next time
        std::remove((file + ".new").c_str());
        std::remove((file + ".old").c_str());
        LOG("fs: cleaned up the replacing of %s", n.c_str());
    }
    removeFile(kReplacing);
    return true;
}

bool readFile(std::string_view path, std::string& out, size_t maxSize) {
    out.clear();
    std::string n = normalize(path);
    if (n.empty()) return false;
    FILE* f = std::fopen(real(n).c_str(), "rb");
    if (!f) return false;
    bool ok = std::fseek(f, 0, SEEK_END) == 0;
    long size = ok ? std::ftell(f) : -1;
    ok = size >= 0 && size_t(size) <= maxSize && std::fseek(f, 0, SEEK_SET) == 0;
    if (ok) {
        out.resize(size_t(size));
        ok = std::fread(out.data(), 1, out.size(), f) == out.size();
    }
    std::fclose(f);
    if (!ok) out.clear();
    return ok;
}

FILE* openRead(std::string_view path) {
    const std::string n = normalize(path);
    return n.empty() ? nullptr : std::fopen(real(n).c_str(), "rb");
}

bool exists(std::string_view path) {
    std::string n = normalize(path);
    struct stat st {};
    return !n.empty() && stat(real(n).c_str(), &st) == 0;
}

long fileSize(std::string_view path) {
    std::string n = normalize(path);
    struct stat st {};
    if (n.empty() || stat(real(n).c_str(), &st) != 0) return -1;
    return long(st.st_size);
}

}  // namespace ltnx::fs
