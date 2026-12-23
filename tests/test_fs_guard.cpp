// Tests for the write guard (PLAN.md section 0). Runs on PC: ctest or ./test_fs_guard
#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <string>

#include "core/fs.hpp"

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
    CHECK(fs::normalize("/config/TilesNX/a.json") == "/config/TilesNX/a.json");
    CHECK(fs::normalize("sdmc:/config//TilesNX/./a") == "/config/TilesNX/a");
    CHECK(fs::normalize("SDMC:/switch/TilesNX/") == "/switch/TilesNX");
    CHECK(fs::normalize("/") == "/");
    CHECK(fs::normalize("").empty());
    CHECK(fs::normalize("config/TilesNX/a").empty());         // relative
    CHECK(fs::normalize("/config/TilesNX/../x").empty());      // ..
    CHECK(fs::normalize("/config/TilesNX\\..\\x").empty());    // backslash
    CHECK(fs::normalize("/config/TilesNX/a:b").empty());       // colon
    CHECK(fs::normalize("/config/TilesNX./a").empty());        // trailing dot
    CHECK(fs::normalize("/config/TilesNX /a").empty());        // trailing space
    CHECK(fs::normalize(std::string("/config/a\0b", 11)).empty()); // control char
}

static void testAllowed() {
    CHECK(fs::isWriteAllowed("/config/TilesNX/start.json"));
    CHECK(fs::isWriteAllowed("/config/TilesNX/sub/dir/x"));
    CHECK(fs::isWriteAllowed("/switch/TilesNX/TilesNX.nro"));
    CHECK(fs::isWriteAllowed("sdmc:/config/TilesNX/log.txt"));
    CHECK(fs::isWriteAllowed("/CONFIG/tilesnx/log.txt"));  // FAT ignores case
    CHECK(fs::isWriteAllowed("/config//TilesNX/./log.txt"));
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
        "/config/TilesNX",              // the folder itself is not a file
        "/switch/TilesNX",
        "/config/TilesNX2/x",           // prefix trick
        "/config/TilesNXevil",
        "/config/TilesNX/../../atmosphere/x",
        "/config/TilesNX/..",
        "/switch/TilesNX\\..\\..\\hbmenu.nro",
        "/switch/other.nro",
        "/x.txt",
        "/",
        "",
        "config/TilesNX/x",
        "romfs:/config/TilesNX/x",
        "sdmc:config/TilesNX/x",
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

// TilesNX as the HOME menu: install, undo, interruptions.
static void testHomeMenu() {
    char tmpl[] = "/tmp/ltnx-home-XXXXXX";
    char* dir = mkdtemp(tmpl);
    CHECK(dir != nullptr);
    if (!dir) return;
    const std::string root = dir, home = root + "/atmosphere/contents/0100000000001000", kept = root + "/config/TilesNX/home";
    auto there = [](const std::string& p) { struct stat st {}; return stat(p.c_str(), &st) == 0; };
    fs::setRoot(root);
    std::string err;
    CHECK(!fs::isHomeMenuOn());
    CHECK(!fs::installHomeMenu("ours", err) && !there(root + "/atmosphere"));  // no Atmosphere: nothing made
    mkdir((root + "/atmosphere").c_str(), 0777);
    mkdir((root + "/atmosphere/contents").c_str(), 0777);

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
    CHECK(fs::isMkdirAllowed("/config/TilesNX"));
    CHECK(fs::isMkdirAllowed("/switch/TilesNX/cache"));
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

    CHECK(fs::makeDirs("/config/TilesNX"));
    CHECK(existsReal(root + "/config/TilesNX"));
    CHECK(fs::writeFileAtomic("/config/TilesNX/a.json", "one"));
    CHECK(fs::writeFileAtomic("/config/TilesNX/a.json", "two"));  // overwrite
    CHECK(fs::fileSize("/config/TilesNX/a.json") == 3);
    CHECK(!existsReal(root + "/config/TilesNX/a.json.tmp"));

    CHECK(!fs::makeDirs("/atmosphere/contents"));
    CHECK(!existsReal(root + "/atmosphere"));
    CHECK(!fs::writeFileAtomic("/hbmenu.nro", "x"));
    CHECK(!existsReal(root + "/hbmenu.nro"));
    CHECK(!fs::writeFileAtomic("/config/TilesNX/../CardsNX/x", "x"));
    CHECK(!existsReal(root + "/config/CardsNX"));
    CHECK(fs::openAppend("/atmosphere/log.txt") == nullptr);
    CHECK(!fs::renameFile("/config/TilesNX/a.json", "/atmosphere/a.json"));
    CHECK(existsReal(root + "/config/TilesNX/a.json"));
    CHECK(!fs::removeFile("/bootloader/hekate_ipl.ini"));

    CHECK(fs::removeFile("/config/TilesNX/a.json"));
    rmdir((root + "/config/TilesNX").c_str());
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
    const std::string cfg = "/config/TilesNX/launch/0100b00b51230000.cfg", staged = "/config/TilesNX/launch/0100b00b51230000.nsp";
    auto put = [](const std::string& path, const char* text) {
        FILE* f = std::fopen(path.c_str(), "wb");
        if (f) std::fputs(text, f), std::fclose(f);
    };
    std::string error, text;

    CHECK(!place(id, 4, 39, "nsp", "cfg", error));  // no /atmosphere/contents: not made
    CHECK(!existsReal(root + "/atmosphere") && !fs::exists(cfg) && !fs::exists(staged));
    mkdir((root + "/atmosphere").c_str(), 0777), mkdir(contents.c_str(), 0777);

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

    // System programs are refused; the general guard still says no to /atmosphere.
    CHECK(!place(0x0100000000001000ULL, 4, 39, "nsp", "cfg", error));
    CHECK(!place(0, 4, 39, "nsp", "cfg", error));
    CHECK(!fs::isWriteAllowed("/atmosphere/contents/0100B00B51230000/exefs.nsp"));

    rmdir(contents.c_str()), rmdir((root + "/atmosphere").c_str());
    rmdir((root + "/config/TilesNX/launch").c_str()), rmdir((root + "/config/TilesNX").c_str());
    rmdir((root + "/config").c_str()), rmdir(root.c_str());
}

int main() {
    testNormalize();
    testAllowed();
    testDenied();
    testMkdir();
    testHomeMenu();
    testWrites();
    testOverride();
    if (g_failed) {
        std::fprintf(stderr, "%d check(s) failed\n", g_failed);
        return 1;
    }
    std::printf("fs guard: all checks passed\n");
    return 0;
}
