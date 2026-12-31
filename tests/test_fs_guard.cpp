// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Tests for the write guard. Runs on PC: ctest or ./test_fs_guard
#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <string>

#include "core/fs.hpp"
#include "core/game_launch.hpp"
#include "core/log.hpp"

namespace fs = ltnx::fs;

static int g_failed = 0;

#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            std::fprintf(stderr, "%s:%d: FAIL: %s\n", __FILE__, __LINE__, #cond); \
            ++g_failed;                                                \
        }                                                              \
    } while (0)

static void testNormalize() {
    CHECK(fs::normalize("/config/HeliumNX/a.json") == "/config/HeliumNX/a.json");
    CHECK(fs::normalize("sdmc:/config//HeliumNX/./a") == "/config/HeliumNX/a");
    CHECK(fs::normalize("SDMC:/switch/HeliumNX/") == "/switch/HeliumNX");
    CHECK(fs::normalize("/") == "/");
    CHECK(fs::normalize("").empty());
    CHECK(fs::normalize("config/HeliumNX/a").empty());         // relative
    CHECK(fs::normalize("/config/HeliumNX/../x").empty());      // ..
    CHECK(fs::normalize("/config/HeliumNX\\..\\x").empty());    // backslash
    CHECK(fs::normalize("/config/HeliumNX/a:b").empty());       // colon
    CHECK(fs::normalize("/config/HeliumNX./a").empty());        // trailing dot
    CHECK(fs::normalize("/config/HeliumNX /a").empty());        // trailing space
    CHECK(fs::normalize(std::string("/config/a\0b", 11)).empty()); // control char
}

static void testAllowed() {
    CHECK(fs::isWriteAllowed("/config/HeliumNX/start.json"));
    CHECK(fs::isWriteAllowed("/config/HeliumNX/sub/dir/x"));
    CHECK(fs::isWriteAllowed("/switch/HeliumNX/HeliumNX.nro"));
    CHECK(fs::isWriteAllowed("sdmc:/config/HeliumNX/log.txt"));
    CHECK(fs::isWriteAllowed("/CONFIG/heliumnx/log.txt"));  // FAT ignores case
    CHECK(fs::isWriteAllowed("/config//HeliumNX/./log.txt"));
}

static void testDenied() {
    const char* denied[] = {
        "/atmosphere/contents/0100000000000352/flags/boot2.flag",
        "/Atmosphere/config/system_settings.ini",
        "/hbmenu.nro",
        "/HBMENU.NRO",
        "/bootloader/hekate_ipl.ini",
        "/switch/CardsNX/CardsNX.nro",
        "/switch/SwitchU/x",
        "/config/CardsNX/x",
        "/config/SwitchU/x",
        "/config/HeliumNX",              // the folder itself is not a file
        "/switch/HeliumNX",
        "/config/HeliumNX2/x",           // prefix trick
        "/config/HeliumNXevil",
        "/config/HeliumNX/../../atmosphere/x",
        "/config/HeliumNX/..",
        "/switch/HeliumNX\\..\\..\\hbmenu.nro",
        "/switch/other.nro",
        "/x.txt",
        "/",
        "",
        "config/HeliumNX/x",
        "romfs:/config/HeliumNX/x",
        "sdmc:config/HeliumNX/x",
    };
    for (const char* p : denied) {
        if (fs::isWriteAllowed(p)) {
            std::fprintf(stderr, "FAIL: write allowed for '%s'\n", p);
            ++g_failed;
        }
    }
}

static std::string slurp(const std::string& p) {
    std::string s;
    if (FILE* f = std::fopen(p.c_str(), "rb")) {
        char b[256];
        size_t n;
        do s.append(b, n = std::fread(b, 1, sizeof b, f)); while (n == sizeof b);
        std::fclose(f);
    }
    return s;
}
static void spit(const std::string& p, const std::string& s) {
    if (FILE* f = std::fopen(p.c_str(), "wb")) {
        std::fwrite(s.data(), 1, s.size(), f);
        std::fclose(f);
    }
}

// HeliumNX as the HOME menu: install, undo, interruptions.
static void testHomeMenu() {
    char tmpl[] = "/tmp/ltnx-home-XXXXXX";
    char* dir = mkdtemp(tmpl);
    CHECK(dir != nullptr);
    if (!dir) return;
    const std::string root = dir, home = root + "/atmosphere/contents/0100000000001000", kept = root + "/config/HeliumNX/home";
    auto there = [](const std::string& p) { struct stat st {}; return stat(p.c_str(), &st) == 0; };
    fs::setRoot(root);
    std::string err;
    CHECK(!fs::isHomeMenuOn());
    CHECK(!fs::installHomeMenu("ours", err) && !there(root + "/atmosphere"));  // no Atmosphere: nothing made
    mkdir((root + "/atmosphere").c_str(), 0777);  // a clean Atmosphere has no contents folder

    // Nothing there before: undo leaves nothing behind.
    CHECK(fs::installHomeMenu("ours", err) && fs::isHomeMenuOn() && slurp(home + "/exefs.nsp") == "ours");
    CHECK(fs::installHomeMenu("ours", err));  // twice is fine
    CHECK(fs::removeHomeMenu(err) && !there(home) && !fs::isHomeMenuOn());
    CHECK(!fs::removeHomeMenu(err));

    // CardsNX there, with more files than the program.
    mkdir(home.c_str(), 0777);
    mkdir((home + "/exefs").c_str(), 0777);
    spit(home + "/exefs.nsp", "cards");
    spit(home + "/exefs/main.npdm", "loose");
    spit(home + "/toolbox.json", "{}");
    CHECK(fs::installHomeMenu("ours", err));
    CHECK(slurp(home + "/exefs.nsp") == "ours" && !there(home + "/exefs") && slurp(home + "/toolbox.json") == "{}");
    CHECK(slurp(kept + "/previous.nsp") == "cards");
    CHECK(!fs::repairHomeMenu() && fs::isHomeMenuOn());  // nothing to repair
    CHECK(fs::removeHomeMenu(err));
    CHECK(slurp(home + "/exefs.nsp") == "cards" && slurp(home + "/exefs/main.npdm") == "loose" && slurp(home + "/toolbox.json") == "{}");
    CHECK(!there(kept + "/previous.nsp") && !there(kept + "/installed.txt"));

    // Another HOME menu was put over ours: leave it, and keep the old one we have.
    CHECK(fs::installHomeMenu("ours", err));
    spit(home + "/exefs.nsp", "newer cards");
    CHECK(!fs::isHomeMenuOn() && !fs::removeHomeMenu(err) && slurp(home + "/exefs.nsp") == "newer cards");
    CHECK(fs::installHomeMenu("ours", err));
    CHECK(slurp(kept + "/previous.nsp") == "newer cards" && slurp(kept + "/previous.nsp.1") == "cards");
    CHECK(fs::removeHomeMenu(err) && slurp(home + "/exefs.nsp") == "newer cards");

    // Power cut after the old one moved away, before ours arrived (or during undo).
    CHECK(fs::installHomeMenu("ours", err));
    CHECK(std::remove((home + "/exefs.nsp").c_str()) == 0);
    CHECK(fs::repairHomeMenu() && slurp(home + "/exefs.nsp") == "newer cards" && !fs::repairHomeMenu());

    // The ordinary write functions still refuse that folder.
    CHECK(!fs::writeFileAtomic("/atmosphere/contents/0100000000001000/exefs.nsp", "x"));
    CHECK(!fs::removeFile("/atmosphere/contents/0100000000001000/exefs.nsp"));
    CHECK(slurp(home + "/exefs.nsp") == "newer cards");
    const std::string cmd = "rm -rf '" + root + "'";
    CHECK(std::system(cmd.c_str()) == 0);
}

static void testMkdir() {
    CHECK(fs::isMkdirAllowed("/config"));
    CHECK(fs::isMkdirAllowed("/switch"));
    CHECK(fs::isMkdirAllowed("/config/HeliumNX"));
    CHECK(fs::isMkdirAllowed("/switch/HeliumNX/cache"));
    CHECK(!fs::isMkdirAllowed("/"));
    CHECK(!fs::isMkdirAllowed("/atmosphere"));
    CHECK(!fs::isMkdirAllowed("/atmosphere/contents"));
    CHECK(!fs::isMkdirAllowed("/config/CardsNX"));
    CHECK(!fs::isMkdirAllowed("/bootloader"));
    CHECK(!fs::isMkdirAllowed("/foo"));
}

static bool existsReal(const std::string& p) {
    struct stat st {};
    return stat(p.c_str(), &st) == 0;
}

// Real file operations against a temporary fake SD card.
static void testWrites() {
    char tmpl[] = "/tmp/ltnx-test-XXXXXX";
    char* dir = mkdtemp(tmpl);
    CHECK(dir != nullptr);
    if (!dir) return;
    std::string root = dir;
    fs::setRoot(root);

    CHECK(fs::makeDirs("/config/HeliumNX"));
    CHECK(existsReal(root + "/config/HeliumNX"));
    CHECK(fs::writeFileAtomic("/config/HeliumNX/a.json", "one"));
    CHECK(fs::writeFileAtomic("/config/HeliumNX/a.json", "two"));  // overwrite
    CHECK(fs::fileSize("/config/HeliumNX/a.json") == 3);
    CHECK(!existsReal(root + "/config/HeliumNX/a.json.tmp"));

    CHECK(!fs::makeDirs("/atmosphere/contents"));
    CHECK(!existsReal(root + "/atmosphere"));
    CHECK(!fs::writeFileAtomic("/hbmenu.nro", "x"));
    CHECK(!existsReal(root + "/hbmenu.nro"));
    CHECK(!fs::writeFileAtomic("/config/HeliumNX/../CardsNX/x", "x"));
    CHECK(!existsReal(root + "/config/CardsNX"));
    CHECK(fs::openAppend("/atmosphere/log.txt") == nullptr);
    CHECK(!fs::renameFile("/config/HeliumNX/a.json", "/atmosphere/a.json"));
    CHECK(existsReal(root + "/config/HeliumNX/a.json"));
    CHECK(!fs::removeFile("/bootloader/hekate_ipl.ini"));
    CHECK(!fs::renameFile("/config/HeliumNX/not-there", "/config/HeliumNX/a.json") && existsReal(root + "/config/HeliumNX/a.json"));

    CHECK(fs::removeFile("/config/HeliumNX/a.json"));
    rmdir((root + "/config/HeliumNX").c_str());
    rmdir((root + "/config").c_str());
    rmdir(root.c_str());
}

static bool place(uint64_t id, int cores, int as, const char* nsp, const char* cfg, std::string& error) {
    return fs::stageLaunchOverride(id, cores, as, nsp, cfg, error) && fs::publishLaunchOverride(id, cores, as);
}

// The one-start exefs.nsp of a 39-bit launch.
void testOverride() {
    char dir[] = "/tmp/ltnx-ovr-XXXXXX";
    CHECK(mkdtemp(dir) != nullptr);
    const std::string root = dir, contents = root + "/atmosphere/contents";
    fs::setRoot(root);
    const uint64_t id = 0x0100B00B51230000ULL;
    const std::string title = contents + "/0100B00B51230000", nsp = title + "/exefs.nsp";
    const std::string cfg = "/config/HeliumNX/launch/0100b00b51230000.cfg", staged = "/config/HeliumNX/launch/0100b00b51230000.nsp";
    auto put = [](const std::string& path, const char* text) {
        FILE* f = std::fopen(path.c_str(), "wb");
        if (f) std::fputs(text, f), std::fclose(f);
    };
    std::string error, text;

    CHECK(!place(id, 4, 39, "nsp", "cfg", error));  // no Atmosphere: nothing made
    CHECK(!existsReal(root + "/atmosphere") && !fs::exists(cfg) && !fs::exists(staged));
    mkdir((root + "/atmosphere").c_str(), 0777);  // without contents, as a clean one

    CHECK(!fs::publishLaunchOverride(id, 4, 39));  // nothing staged
    CHECK(fs::stageLaunchOverride(id, 4, 39, "nsp", "cfg", error) && !existsReal(title));  // crash here: no game touched
    CHECK(fs::cleanLaunchOverrides() == 1 && !fs::exists(cfg) && !fs::exists(staged) && !existsReal(title));
    CHECK(place(id, 4, 39, "nsp", "cfg", error) && error.empty());
    CHECK(fs::readFile("/atmosphere/contents/0100B00B51230000/exefs.nsp", text) && text == "nsp");
    CHECK(fs::exists(cfg) && !fs::exists(staged));
    CHECK(!place(id, 4, 39, "other", "cfg", error));  // never over an existing one
    CHECK(fs::cleanLaunchOverrides() == 1);                      // an interrupted launch
    CHECK(!existsReal(title) && !fs::exists(cfg));
    CHECK(fs::cleanLaunchOverrides() == 0);

    // Cut off during the launch, and then a mod was put there by hand: that one stays.
    CHECK(place(id, 4, 39, "nsp", "cfg", error));
    put(nsp, "a mod");
    CHECK(fs::cleanLaunchOverrides() == 1 && !fs::exists(cfg));
    CHECK(fs::readFile("/atmosphere/contents/0100B00B51230000/exefs.nsp", text) && text == "a mod");
    unlink(nsp.c_str()), rmdir(title.c_str());

    // The user's mods stay, whatever is lying around.
    mkdir(title.c_str(), 0777), put(nsp, "mod");
    CHECK(!place(id, 4, 39, "nsp", "cfg", error) && !error.empty());
    CHECK(!fs::removeLaunchOverride(id));                                   // no cfg: not ours
    CHECK(fs::writeFileAtomic(cfg, "x") && fs::writeFileAtomic(staged, "y"));  // stopped before the rename
    CHECK(fs::cleanLaunchOverrides() == 1);
    CHECK(fs::readFile("/atmosphere/contents/0100B00B51230000/exefs.nsp", text) && text == "mod");
    unlink(nsp.c_str());
    mkdir((title + "/exefs").c_str(), 0777);
    CHECK(fs::canHostLaunch(id, 4, 39));  // empty folder
    {  // a lone main.npdm: only with the same settings
        std::string npdm(0x100, '\0');
        npdm.replace(0, 4, "META");
        npdm[0x0C] = 0x07;                       // 39-bit
        npdm[0x70] = char(0x80);                 // ACI0
        npdm[0xB0] = 0x40, npdm[0xB4] = 4;       // its kernel capabilities
        npdm.replace(0xC0, 4, "\xF7\x73\x00\x03", 4);  // cores 0-3
        const std::string file = title + "/exefs/main.npdm", code = title + "/exefs/main";
        FILE* f = std::fopen(file.c_str(), "wb");
        CHECK(f && std::fwrite(npdm.data(), 1, npdm.size(), f) == npdm.size());
        if (f) std::fclose(f);
        CHECK(fs::canHostLaunch(id, 4, 39) && !fs::canHostLaunch(id, 3, 39) && !fs::canHostLaunch(id, 4, 36));
        put(code, "game");  // GTA V: its own program would start
        CHECK(!fs::canHostLaunch(id, 4, 39) && !place(id, 4, 39, "nsp", "cfg", error));
        CHECK(!existsReal(nsp) && !fs::exists(cfg));
        unlink(code.c_str());
        CHECK(place(id, 4, 39, "nsp", "cfg", error) && fs::removeLaunchOverride(id));
        CHECK(existsReal(file));  // left as it was
        int c = 0, as = 0;
        for (size_t n = 0; n < npdm.size(); n += 7) fs::readNpdm(std::string_view(npdm).substr(0, n), c, as);
        npdm[0x73] = char(0xFF);  // offset far outside
        CHECK(!fs::readNpdm(npdm, c, as) && !fs::readNpdm("", c, as));
        unlink(file.c_str());
    }
    rmdir((title + "/exefs").c_str());
    put(title + "/owner.txt", "x");  // other files in the folder stay
    CHECK(place(id, 4, 39, "nsp", "cfg", error) && fs::removeLaunchOverride(id));
    CHECK(existsReal(title + "/owner.txt") && !existsReal(nsp));
    unlink((title + "/owner.txt").c_str()), rmdir(title.c_str());

    // A real game with other settings: only its main.npdm, for one start.
    {
        const std::string loose = title + "/exefs", file = loose + "/main.npdm";
        CHECK(fs::placeGameSettings(id, "ours", error) && error.empty() && fs::readFile("/atmosphere/contents/0100B00B51230000/exefs/main.npdm", text) && text == "ours");
        CHECK(!existsReal(nsp) && !fs::exists(staged));
        CHECK(!fs::placeGameSettings(id, "again", error));  // one at a time
        CHECK(fs::cleanLaunchOverrides() == 1 && !existsReal(title));
        CHECK(!fs::removeGameSettings(id));
        mkdir(title.c_str(), 0777), mkdir(loose.c_str(), 0777), put(loose + "/subsdk9", "mod");  // a mod without settings: stays
        CHECK(fs::placeGameSettings(id, "ours", error) && fs::removeGameSettings(id) && existsReal(loose + "/subsdk9") && !existsReal(file));
        CHECK(fs::placeGameSettings(id, "ours", error));
        put(file, "newer mod");  // someone put another one there meanwhile
        CHECK(fs::removeGameSettings(id) && fs::readFile("/atmosphere/contents/0100B00B51230000/exefs/main.npdm", text) && text == "newer mod");
        CHECK(!fs::placeGameSettings(id, "ours", error) && !error.empty());
        unlink(file.c_str());
        put(nsp, "mod");
        CHECK(!fs::canPlaceGameSettings(id) && !fs::placeGameSettings(id, "ours", error));
        unlink(nsp.c_str()), unlink((loose + "/subsdk9").c_str()), rmdir(loose.c_str()), rmdir(title.c_str());
        CHECK(!fs::placeGameSettings(0x0100000000001000ULL, "ours", error));
        CHECK(!existsReal(contents + "/0100000000001000"));

        ltnx::GameShape g {id, 3, 36, false, 0}, back;
        CHECK(!ltnx::loadGameShape(id, back) && ltnx::saveGameShape(g) && ltnx::loadGameShape(id, back) && back.addressSpace == 36);
        g.addressSpace = 39, g.systemResource = 0x1000000;
        CHECK(ltnx::saveGameShape(g) && ltnx::saveGameShape({id + 0x10000, 4, 32, true, 0}) && ltnx::loadGameShape(id, back) && back.systemResource == 0x1000000);
        CHECK(ltnx::loadGameShape(id + 0x10000, back) && back.noAlias && back.cores == 4);
        CHECK(!ltnx::gameShapeProblem(g, 4, 36).empty() && ltnx::gameShapeProblem(g, 4, 39).empty() && !ltnx::gameShapeProblem(back, 0, 39).empty());
        std::string base, out;
        FILE* f = std::fopen(HBL_NPDM, "rb");
        CHECK(f != nullptr);
        if (f) base.resize(0x4000), base.resize(std::fread(base.data(), 1, base.size(), f)), std::fclose(f);
        int c = 0, as = 0;
        CHECK(ltnx::buildGameNpdm(base, {id, 3, 36, false, 0}, 4, 39, out) && out.size() == base.size() && fs::readNpdm(out, c, as) && c == 4 && as == 39 && (out[0x0C] & 1));
        CHECK(ltnx::buildGameNpdm(base, {id, 3, 36, false, 0}, 4, 0, out) && fs::readNpdm(out, c, as) && c == 4 && as == 36);
        CHECK(ltnx::buildGameNpdm(base, {id, 3, 32, false, 0}, 4, 0, out) && fs::readNpdm(out, c, as) && as == 32 && !(out[0x0C] & 1));
        for (size_t n = 0; n < base.size(); n += 5) ltnx::buildGameNpdm(std::string_view(base).substr(0, n), g, 4, 39, out);  // cut off: never outside it
        CHECK(!ltnx::buildGameNpdm("", g, 4, 39, out));
        CHECK(fs::removeFile("/config/HeliumNX/launch/games.txt"));
    }

    // System programs are refused; the general guard still says no to /atmosphere.
    CHECK(!place(0x0100000000001000ULL, 4, 39, "nsp", "cfg", error));
    CHECK(!place(0, 4, 39, "nsp", "cfg", error));
    CHECK(!fs::isWriteAllowed("/atmosphere/contents/0100B00B51230000/exefs.nsp"));

    rmdir(contents.c_str()), rmdir((root + "/atmosphere").c_str());
    rmdir((root + "/config/HeliumNX/launch").c_str()), rmdir((root + "/config/HeliumNX").c_str());
    rmdir((root + "/config").c_str()), rmdir(root.c_str());
}

// USB 3: one line in Atmosphere's settings file, everything else as it was.
static void testUsb3() {
    const std::string on = "usb30_force_enabled = u8!0x1", off = "usb30_force_enabled = u8!0x0";
    CHECK(fs::withUsb3("", true) == "[usb]\n" + on + "\n");
    CHECK(fs::withUsb3("[a]\nb = u8!0x1", true) == "[a]\nb = u8!0x1\n[usb]\n" + on + "\n");      // no line break at the end
    CHECK(fs::withUsb3("[a]\r\nb = c\r\n", true) == "[a]\r\nb = c\r\n[usb]\r\n" + on + "\r\n");  // Windows line breaks
    CHECK(fs::withUsb3("[usb]\r\n" + off + "\r\n[x]\r\n", true) == "[usb]\r\n" + on + "\r\n[x]\r\n");
    // Atmosphere's own template: the line is a comment there.
    CHECK(fs::withUsb3("[usb]\n; " + off + "\n[ro]\n", true) == "[usb]\n" + on + "\n; " + off + "\n[ro]\n");
    CHECK(fs::withUsb3("[usb]", true) == "[usb]\n" + on + "\n");
    // Twice in the file, and the same name in another section.
    CHECK(fs::withUsb3("[usb]\n" + on + "\n[x]\n" + on + "\n[usb]\n" + on, false) == "[usb]\n" + off + "\n[x]\n" + on + "\n[usb]\n" + off);
    CHECK(fs::withUsb3("[usb]\nusb30_force_enabled=u8!1 ; note\n", false) == "[usb]\n" + off + "\n");
    for (const char* t : {"", "[usb]\n", "[a]\nb=c\n", "\xEF\xBB\xBF[usb]\nx = y"}) {
        const std::string once = fs::withUsb3(t, true);
        CHECK(fs::withUsb3(once, true) == once && fs::withUsb3(fs::withUsb3(once, false), true) == once);
    }

    char tmpl[] = "/tmp/ltnx-usb3-XXXXXX";
    char* dir = mkdtemp(tmpl);
    CHECK(dir != nullptr);
    if (!dir) return;
    const std::string root = dir, ini = root + "/atmosphere/config/system_settings.ini", kept = root + "/config/HeliumNX/atmosphere";
    auto there = [](const std::string& p) { struct stat st {}; return stat(p.c_str(), &st) == 0; };
    fs::setRoot(root);
    std::string err;
    bool is = false;
    CHECK(!fs::setUsb3(true, err) && !err.empty() && !there(root + "/atmosphere"));  // no Atmosphere: nothing made
    mkdir((root + "/atmosphere").c_str(), 0777);
    CHECK(!fs::readUsb3(is));
    CHECK(fs::setUsb3(true, err) && err.empty() && fs::readUsb3(is) && is && slurp(ini) == "[usb]\n" + on + "\n");
    CHECK(!there(kept + "/system_settings.before.ini") && !there(kept + "/system_settings.new"));
    CHECK(fs::setUsb3(false, err) && fs::readUsb3(is) && !is);

    const std::string mine = "[atmosphere]\n; mine\nenable_dns_mitm = u8!0x1\n";
    spit(ini, mine);
    CHECK(!fs::readUsb3(is));
    CHECK(fs::setUsb3(true, err) && slurp(ini) == mine + "[usb]\n" + on + "\n" && slurp(kept + "/system_settings.before.ini") == mine);
    CHECK(fs::setUsb3(true, err) && slurp(kept + "/system_settings.before.ini") == mine);  // no change: no write
    const std::string first = slurp(kept + "/system_settings.original.ini");  // from the first change to a file that was there
    CHECK(!first.empty());
    CHECK(fs::setUsb3(false, err) && fs::setUsb3(true, err) && slurp(kept + "/system_settings.original.ini") == first);  // never replaced

    // Power cut after the old file went, before the new one arrived.
    spit(kept + "/system_settings.new", "new");
    CHECK(!fs::repairUsb3() && !there(kept + "/system_settings.new") && slurp(ini) != "new");  // file still there: leave it
    spit(kept + "/system_settings.new", "new");
    CHECK(std::remove(ini.c_str()) == 0 && fs::repairUsb3() && slurp(ini) == "new" && !fs::repairUsb3());

    // Too big to be a settings file: not touched.
    spit(ini, std::string(300 * 1024, ';'));
    CHECK(!fs::setUsb3(true, err) && slurp(ini).size() == 300 * 1024);
    // The ordinary write functions still refuse it.
    CHECK(!fs::writeFileAtomic("/atmosphere/config/system_settings.ini", "x") && !fs::removeFile("/atmosphere/config/system_settings.ini"));
}

// The fifth exception: one homebrew, only where it is.
static void testReplaceHomebrew() {
    char tmpl[] = "/tmp/ltnx-replace-XXXXXX";
    const char* dir = mkdtemp(tmpl);
    CHECK(dir != nullptr);
    if (!dir) return;
    const std::string root = dir;
    auto there = [](const std::string& path) { struct stat st {}; return stat(path.c_str(), &st) == 0; };
    fs::setRoot(root);
    CHECK(std::system(("mkdir -p '" + root + "/switch/app' '" + root + "/switch/CardsNX' '" + root + "/switch/HeliumNX' '" + root + "/atmosphere'").c_str()) == 0);
    auto replace = [](const std::string& path, std::string_view with) {
        return fs::replaceHomebrew(path, [with](const fs::Write& write) { return write(with.data(), with.size() / 2) && write(with.data() + with.size() / 2, with.size() - with.size() / 2); });
    };
    const std::string app = root + "/switch/app/app.nro";
    spit(app, "old"), spit(root + "/switch/CardsNX/a.nro", "old"), spit(root + "/hbmenu.nro", "old"), spit(root + "/switch/HeliumNX/HeliumNX.nro", "old");
    spit(root + "/switch/app/data.bin", "old"), spit(root + "/atmosphere/a.nro", "old");
    for (const char* p : {"/switch/CardsNX/a.nro", "/switch/cardsnx/A.NRO", "/hbmenu.nro", "/switch/HeliumNX/HeliumNX.nro", "/switch/app/data.bin", "/atmosphere/a.nro", "/switch/app/none.nro",
                          "/switch/../hbmenu.nro", "/switch/app", ""})
        CHECK(!fs::canReplaceHomebrew(p) && !replace(p, "new"));
    CHECK(slurp(root + "/switch/CardsNX/a.nro") == "old" && slurp(root + "/hbmenu.nro") == "old" && slurp(root + "/switch/app/data.bin") == "old");
    CHECK(replace("/switch/app/app.nro", "new") && slurp(app) == "new" && !there(app + ".old") && !there(app + ".new"));
    CHECK(!fs::repairHomebrew());
    // It turns out to be damaged halfway: the old one stays.
    CHECK(!fs::replaceHomebrew("/switch/app/app.nro", [](const fs::Write& write) { return write("half", 4) && false; }) && slurp(app) == "new" && !there(app + ".new"));
    // Cut off between the two renames: the old one comes back.
    CHECK(std::rename(app.c_str(), (app + ".old").c_str()) == 0);
    spit(app + ".new", "half"), spit(root + "/config/HeliumNX/replacing.txt", "/switch/app/app.nro");
    CHECK(fs::repairHomebrew() && slurp(app) == "new" && !there(app + ".old") && !there(app + ".new") && !fs::repairHomebrew());
    // Cut off while writing.
    spit(app + ".new", "half"), spit(root + "/config/HeliumNX/replacing.txt", "/switch/app/app.nro");
    CHECK(fs::repairHomebrew() && slurp(app) == "new" && !there(app + ".new"));
    // A note that names something else does nothing.
    spit(root + "/switch/CardsNX/a.nro.old", "x"), spit(root + "/config/HeliumNX/replacing.txt", "/switch/CardsNX/a.nro");
    CHECK(fs::repairHomebrew() && there(root + "/switch/CardsNX/a.nro.old"));
    // Somebody's own .old file stays.
    spit(app + ".old", "mine");
    CHECK(!replace("/switch/app/app.nro", "newer") && slurp(app + ".old") == "mine" && slurp(app) == "new");
    // The ordinary write functions still refuse it.
    CHECK(!fs::writeFileAtomic("/switch/app/app.nro", "x") && !fs::removeFile("/switch/app/app.nro"));
    CHECK(std::system(("rm -rf '" + root + "'").c_str()) == 0);
}

// The ninth exception: a homebrew the user deletes, with or without its folder.
static void testDeleteHomebrew() {
    char tmpl[] = "/tmp/ltnx-delete-XXXXXX";
    const char* dir = mkdtemp(tmpl);
    CHECK(dir != nullptr);
    if (!dir) return;
    const std::string root = dir;
    auto there = [&](const std::string& path) { struct stat st {}; return stat((root + path).c_str(), &st) == 0; };
    fs::setRoot(root);
    CHECK(std::system(("cd '" + root + "' && mkdir -p switch/app/data/deep switch/app/empty switch/two switch/CardsNX switch/SwitchU switch/HeliumNX switch/mine/sub other atmosphere Nintendo").c_str()) == 0);
    for (const char* f : {"/switch/lone.nro", "/switch/app/App.nro", "/switch/app/save.bin", "/switch/app/data/a.bin", "/switch/app/data/deep/b.bin", "/switch/app/data/Tool.nro", "/switch/two/one.nro",
                          "/switch/two/two.nro", "/switch/CardsNX/a.nro", "/switch/SwitchU/a.nro", "/switch/HeliumNX/HeliumNX.nro", "/switch/HeliumNX/x.nro", "/switch/mine/m.nro", "/switch/mine/sub/HeliumNX.nro",
                          "/other/a.nro", "/hbmenu.nro", "/atmosphere/a.nro"})
        spit(root + f, "12345");
    std::atomic<int> gone {0};
    std::atomic<bool> stop {false};
    for (const char* p : {"/switch/CardsNX/a.nro", "/switch/cardsnx/A.NRO", "/switch/SwitchU/a.nro", "/switch/HeliumNX/HeliumNX.nro", "/switch/HeliumNX/x.nro", "/switch/mine/sub/HeliumNX.nro", "/other/a.nro",
                          "/hbmenu.nro", "/atmosphere/a.nro", "/switch/app", "/switch", "/switch/", "/switch/app/save.bin", "/switch/app/none.nro", "/switch/../hbmenu.nro", "/switch/app/../lone.nro", "/", "", "switch/lone.nro"}) {
        CHECK(!fs::canDeleteHomebrew(p) && fs::homebrewFolder(p).empty());
        CHECK(!fs::deleteHomebrew(p, false, gone) && !fs::deleteHomebrew(p, true, gone));
    }
    CHECK(gone == 0 && there("/switch/CardsNX/a.nro") && there("/switch/SwitchU/a.nro") && there("/switch/HeliumNX/HeliumNX.nro") && there("/switch/mine/sub/HeliumNX.nro") && there("/hbmenu.nro") && there("/other/a.nro"));
    // Directly in /switch: there is no folder to go, only the file.
    CHECK(fs::canDeleteHomebrew("/switch/lone.nro") && fs::homebrewFolder("/switch/lone.nro").empty() && fs::homebrewFolder("sdmc:/switch//lone.nro").empty());
    CHECK(!fs::deleteHomebrew("/switch/lone.nro", true, gone) && there("/switch/lone.nro") && there("/switch/app/App.nro"));
    CHECK(fs::deleteHomebrew("/switch/lone.nro", false, gone) && gone == 1 && !there("/switch/lone.nro") && there("/switch/two/one.nro"));
    // HeliumNX is somewhere in it: the folder stays.
    CHECK(fs::homebrewFolder("/switch/mine/m.nro") == "/switch/mine" && fs::lookInFolder("/switch/mine", "/switch/mine/m.nro", stop).own);
    CHECK(!fs::deleteHomebrew("/switch/mine/m.nro", true, gone) && there("/switch/mine/m.nro") && there("/switch/mine/sub/HeliumNX.nro"));
    // Only the app: what is next to it stays.
    CHECK(fs::deleteHomebrew("/switch/two/one.nro", false, gone) && !there("/switch/two/one.nro") && there("/switch/two/two.nro"));
    // The folder, with what is in it.
    const fs::FolderFacts facts = fs::lookInFolder("/switch/app", "/switch/app/App.nro", stop);
    CHECK(facts.known && !facts.own && facts.files == 5 && facts.bytes == 25 && facts.apps == std::vector<std::string> {"data/Tool.nro"});
    stop = true;
    CHECK(!fs::lookInFolder("/switch/app", "/switch/app/App.nro", stop).known);  // the page was closed
    stop = false;
    gone = 0;
    if (geteuid() != 0) {  // something in it cannot go: the app stays, so that it can be tried again
        CHECK(chmod((root + "/switch/app/data/deep").c_str(), 0555) == 0);
        CHECK(!fs::deleteHomebrew("/switch/app/App.nro", true, gone) && there("/switch/app/App.nro") && there("/switch/app/data/deep/b.bin"));
        CHECK(chmod((root + "/switch/app/data/deep").c_str(), 0755) == 0);
    }
    CHECK(fs::deleteHomebrew("/switch/APP/app.NRO", true, gone) == there("/switch/APP"));  // the PC sees another name, the card does not
    CHECK(fs::deleteHomebrew("sdmc:/switch/app/App.nro", true, gone) && gone == 5 && !there("/switch/app") && there("/switch/two/two.nro") && there("/switch/mine/m.nro"));
    CHECK(!fs::lookInFolder("/switch/app", "/switch/app/App.nro", stop).known);
    CHECK(std::system(("rm -rf '" + root + "'").c_str()) == 0);
}

// The log lives next to the launcher; the one of 0.9.24 and older moves along.
static void testLog() {
    namespace log = ltnx::log;
    char dir[] = "/tmp/ltnx-log-XXXXXX";
    CHECK(mkdtemp(dir) != nullptr);
    const std::string root = dir, now = root + "/switch/HeliumNX/log", before = root + "/config/HeliumNX/log";
    fs::setRoot(root);
    CHECK(fs::makeDirs("/config/HeliumNX"));
    spit(before + ".txt", "earlier\n"), spit(before + ".old.txt", "long ago\n");
    log::open();
    LOG("now");
    CHECK(log::text().rfind("earlier\n", 0) == 0 && log::text().find("now\n") != std::string::npos);
    log::close();
    CHECK(!existsReal(before + ".txt") && !existsReal(before + ".old.txt") && slurp(now + ".old.txt") == "long ago\n");
    // Back to an older version for a while, which wrote its own again: that one is the newest.
    spit(before + ".txt", "older version\n");
    log::open(), log::close();
    CHECK(slurp(now + ".txt") == "older version\n" && slurp(now + ".old.txt").rfind("earlier\n", 0) == 0 && !existsReal(before + ".txt"));
    // Too long: it becomes the old one. Nothing else moves on the next start.
    spit(now + ".txt", std::string(257 * size_t(1024), 'x'));
    log::open(), log::close(), log::open(), log::close();
    CHECK(slurp(now + ".txt").empty() && slurp(now + ".old.txt").size() == 257 * size_t(1024));
    CHECK(std::system(("rm -rf '" + root + "'").c_str()) == 0);
}

int main() {
    testLog();
    testNormalize();
    testAllowed();
    testDenied();
    testMkdir();
    testHomeMenu();
    testUsb3();
    testReplaceHomebrew();
    testDeleteHomebrew();
    testWrites();
    testOverride();
    if (g_failed) {
        std::fprintf(stderr, "%d check(s) failed\n", g_failed);
        return 1;
    }
    std::printf("fs guard: all checks passed\n");
    return 0;
}
