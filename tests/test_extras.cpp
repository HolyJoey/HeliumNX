// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Backups, app looks, SteamGridDB answers and the picture slots of the renderer.
#include <algorithm>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#include <zlib.h>

#include <atomic>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <vector>

#include <nanovg/image_slots.hpp>

#include "core/art.hpp"
#include "core/backup.hpp"
#include "core/clock.hpp"
#include "core/config.hpp"
#include "core/fs.hpp"
#include "core/greeny.hpp"
#include "core/looks.hpp"
#include "core/space.hpp"
#include "core/screenshots.hpp"
#include "core/digest.hpp"
#include "core/zip.hpp"
#include "core/phone_link.hpp"
#include "core/play.hpp"
#include "core/play_times.hpp"
#include "core/side_task.hpp"
#include "core/report.hpp"
#include "core/steamgrid.hpp"
#include "core/steamgrid_key.hpp"
#include "core/text.hpp"
#include "core/updates.hpp"
#include "core/versions.hpp"

#include <monocypher-ed25519.h>
#include "gfx/pixels.hpp"
#include "stubs/http_fake.hpp"

using namespace ltnx;

static int g_failed = 0;
#define CHECK(x) \
    do { \
        if (!(x)) { \
            std::fprintf(stderr, "%s:%d: failed: %s\n", __FILE__, __LINE__, #x); \
            ++g_failed; \
        } \
    } while (0)

// Greeny's files are only read: what counts is what its list still has, once each.
static void testGreeny() {
    using Count = GreenyCounts::Count;
    const char* list = "# Game\r\n[first]\r\nname=Primero\r\nname.en=First\r\n\r\n[ second ]\nname=[x]\n[third]\n";
    CHECK((countGreeny(list, "") == Count {0, 3}));
    CHECK((countGreeny(list, "first|1766000000|1\r\nsecond|0|0\nsecond|5|1\ngone|7|1\n\n") == Count {2, 3}));
    CHECK((countGreeny("", "first|1|1") == Count {}));
    CHECK((countGreeny("[\n[]\nname", "|") == Count {}));

    char folder[] = "/tmp/heliumnx-greeny-XXXXXX";
    CHECK(mkdtemp(folder));
    fs::setRoot(folder);
    const uint64_t zelda = 0x01007EF00011E000ULL, other = 0x0100000000010000ULL;
    CHECK(readGreeny({zelda, other}).empty());  // no Greeny on the card
    const std::filesystem::path root = std::filesystem::path(folder) / "config/greeny";
    for (const char* f : {"info", "unlocked", "stamps", "stamped"}) std::filesystem::create_directories(root / f);
    std::ofstream(root / "info/01007EF00011E000.txt") << list;
    std::ofstream(root / "unlocked/01007EF00011E000.txt") << "third|1|1\n";
    std::ofstream(root / "stamps/01007EF00011E000.inf") << "[a]\n[b]\n";

    std::atomic<int> setups {0};
    Greeny greeny([&] { ++setups; });
    const auto wait = [&](uint64_t now) {
        bool changed = false;
        for (int i = 0; i < 500 && greeny.busy(); ++i) changed |= greeny.poll(now), usleep(2000);
        return changed;
    };
    CHECK(!greeny.poll(1));
    greeny.ask({other});
    greeny.ask({zelda, other});  // while the first is read: this one follows
    CHECK(wait(1));
    CHECK(setups == 2 && greeny.all().size() == 1);
    CHECK((greeny.all().at(zelda) == GreenyCounts {{1, 3}, {0, 2}}));
    std::ofstream(root / "stamped/01007EF00011E000.txt") << "b|9|1\n";
    greeny.again(100);
    CHECK(!greeny.poll(99) && !greeny.busy());
    greeny.poll(100);
    CHECK(greeny.busy() && wait(100));
    CHECK((greeny.all().at(zelda).stamps == Count {1, 2}));
    std::filesystem::remove_all(folder);
}

// The times from before show at once; new ones come from the worker, and what is not told stays.
static void testPlayTimes() {
    char folder[] = "/tmp/ltnx-times-XXXXXX";
    CHECK(mkdtemp(folder) != nullptr);
    fs::setRoot(folder);
    fs::makeDirs("/config/HeliumNX");
    const PlayedMap some {{0x0100000000010000, {90, 1700000000}}, {0xFFFFFFFFFFFFFFFF, {1, 2}}};
    CHECK(parsePlayed(serializePlayed(some)) == some);
    CHECK(parsePlayed("nonsense\n\n0 1 2\n12").empty());
    std::atomic<int> asked {0};
    std::atomic<bool> silent {false};
    auto query = [&](uint64_t id, const std::string& user, Played& out) {
        ++asked;
        if (!user.empty()) return id != 1 || user != "b" ? (out = {id, 7}, true) : false;
        if (silent || id == 3) return false;
        if (id != 2) out = {id * 10, 5};
        return true;
    };
    {
        PlayTimes times({}, query);
        auto finish = [&] {
            bool changed = false;
            while (times.busy()) changed |= times.poll(), usleep(500);
            return changed;
        };
        CHECK(!times.busy() && !times.poll() && !times.find(1));
        times.ask({1, 2, 3});
        times.ask({4});  // while busy: comes after
        CHECK(finish());
        CHECK(asked == 4 && times.find(1) && times.find(1)->minutes == 10 && !times.find(2) && !times.find(3) && times.find(4));
        times.ask({1, 4});
        CHECK(!finish() && asked == 4);  // known since the start: not asked again
        times.again(4);
        times.ask({1, 3, 4});
        CHECK(!finish() && asked == 6);  // the one that was played, and the one without an answer
        silent = true;
        times.again(1);
        times.ask({1, 4});
        CHECK(!finish() && asked == 7 && times.find(1));
        // Something else is wanted from the console: it waits, and goes on afterwards.
        times.hold(true);
        times.ask({1, 5});
        usleep(30000);
        CHECK(times.busy() && times.held() && asked == 7);
        times.hold(false);
        silent = false;
        CHECK(finish() && asked == 9 && times.find(5));
        times.hold(true);
        times.ask({6, 7, 8, 9});  // ends while it waits
    }
    {   // a slow console gets as much time for others
        using Clock = std::chrono::steady_clock;
        PlayTimes slow({}, [](uint64_t, const std::string&, Played&) { usleep(30000); return true; }, false);
        const auto from = Clock::now();
        slow.ask({1, 2, 3});
        while (slow.busy()) slow.poll(), usleep(500);
        CHECK(Clock::now() - from >= std::chrono::milliseconds(3 * 30 + 2 * 30));
    }
    PlayTimes after({}, query);
    after.load();
    CHECK(after.find(4) && after.find(4)->minutes == 40 && !after.find(2));
    {  // of one user: never mixed with another's, and not written down
        PlayTimes one({}, query, false);
        const auto finish = [&] {
            bool changed = false;
            while (one.busy()) changed |= one.poll(), usleep(500);
            return changed;
        };
        one.ask({1, 4}, "a");
        CHECK(finish() && one.user() == "a" && one.find(1) && one.find(4)->minutes == 4);
        one.ask({1, 4}, "b");
        CHECK(finish() && one.user() == "b" && !one.find(1) && one.find(4));
        one.ask({1}, "c");
        CHECK(finish() && one.user() == "c");
        PlayTimes saved({}, query);
        saved.load();
        CHECK(saved.find(4) && saved.find(4)->minutes == 40);
    }
    std::filesystem::remove_all(folder);
}

// Pictures come and go in changing order; no two of one frame may share a slot.
static void testSlots() {
    nvg::ImageSlots<256> slots;
    std::srand(1);
    int next = 1, clashes = 0, missing = 0;
    std::vector<int> live;
    live.reserve(64);
    for (int i = 0; i < 30; ++i) live.push_back(next++);
    for (int frame = 0; frame < 5000; ++frame) {
        std::map<int, int> used;
        for (int image : live) {
            bool isNew = false;
            const int slot = slots.acquire(image, isNew);
            missing += slot < 0;
            const auto [it, first] = used.emplace(slot, image);
            clashes += !first;
        }
        if (frame % 3 == 0) {
            const size_t k = size_t(std::rand()) % live.size();
            slots.release(live[k]);
            live[k] = next++;
            std::swap(live[k], live[size_t(std::rand()) % live.size()]);
        }
    }
    CHECK(clashes == 0);
    CHECK(missing == 0);
}

static void testLooks() {
    std::vector<AppEntry> cat(2);
    cat[0].nroPath = "/switch/a.nro";
    cat[1].nroPath = "/switch/b.nro";
    LookStore s;
    CHECK(s.note(cat, 1000) && !s.note(cat, 1000));
    CHECK(!s.isNew("nro:/switch/a.nro", 1000));  // there from the start
    cat.emplace_back().nroPath = "/switch/c.nro";
    CHECK(s.note(cat, 5000) && s.isNew("nro:/switch/c.nro", 5001));
    CHECK(!s.isNew("nro:/switch/c.nro", 5000 + kNewSeconds) && !s.isNew("nro:/switch/zzz.nro", 5001));
    s.items["nro:/switch/a.nro"].picture = "x.png";
    s.items["nro:/switch/a.nro"].hero = "h.jpg", s.items["nro:/switch/a.nro"].cover = "c.jpg", s.items["nro:/switch/a.nro"].logo = "l.png", s.items["nro:/switch/a.nro"].card = "backgrounds/s.jpg";
    s.items["nro:/switch/a.nro"].hidden = true;
    LookStore back;
    CHECK(parseLooks(serializeLooks(s), back) && back.items == s.items && !back.fresh);
    back.items["nro:/switch/c.nro"].opened = true;
    CHECK(!back.isNew("nro:/switch/c.nro", 5001));
    CHECK(parseLooks(R"({"apps":{"k":{"picture":"../../x.png","background":"/x.png","logo":"a/b.png","stageCard":"../y.jpg"}}})", back));
    CHECK(back.get("k").card.empty() && back.get("k").picture.empty() && back.get("k").hero.empty() && back.get("k").logo.empty());
    CHECK(parseLooks(R"({"apps":{"k":{"picture":"icons/x.png","background":"backgrounds/../x.png","cover":"covers/é.jpg"}}})", back));
    CHECK(back.items["k"].picture == "icons/x.png" && back.items["k"].hero.empty() && back.items["k"].cover == "covers/é.jpg");
    CHECK(!parseLooks("{", back));
}

static void testBackup() {
    namespace sfs = std::filesystem;
    const sfs::path root = sfs::temp_directory_path() / "ltnx_test_backup";
    sfs::remove_all(root);
    sfs::create_directories(root);
    fs::setRoot(root.string());
    const std::string c = "/config/HeliumNX/";
    CHECK(makeBackup(1000000000).empty());  // nothing to back up
    fs::makeDirs("/config/HeliumNX");
    CHECK(fs::writeFileAtomic(c + "start.json", "one") && fs::writeFileAtomic(c + "settings.json", "set"));
    const std::string first = makeBackup(1000000000), second = makeBackup(1000000000);
    CHECK(isBackupName(first) && isBackupName(second) && first != second);
    CHECK(listBackups(root.string()).size() == 2 && listBackups(root.string())[0] == second);
    fs::writeFileAtomic(c + "start.json", "two");
    fs::writeFileAtomic(c + "apps.json", "later");
    CHECK(restoreBackup(first, 1000000500));
    std::string text;
    CHECK(fs::readFile(c + "start.json", text) && text == "one");
    CHECK(!fs::exists(c + "apps.json"));  // was not there then
    const auto all = listBackups(root.string());
    CHECK(all.size() == 3 && fs::readFile(c + "backups/" + all[0] + "/apps.json", text) && text == "later");
    CHECK(!restoreBackup("../..", 1) && !restoreBackup("2001-01-01 00-00-00", 1));
    CHECK(!isBackupName("2026-12-23 19-45-1x") && !isBackupName("2026-12-23 19-45-10/a"));
    CHECK(backupTitle("2026-12-23 19-45-10") == "23 Dec 2026, 19:45");
    sfs::remove_all(root);
}

static void testSteamGrid() {
    const std::string key = "0123456789abcdef0123456789abcdef";  // made up
    CHECK(findSteamGridKey("{\"steamGridDbApiKey\": \"" + key + "\"}") == key);
    CHECK(findSteamGridKey("[art]\nsgdb_key=" + key + "\n") == key);
    CHECK(findSteamGridKey("{\"other\":\"" + key + "\"}").empty());
    {   // found in SwitchU's settings, but only ours after a yes
        char tmpl[] = "/tmp/ltnx-key-XXXXXX";
        const char* dir = mkdtemp(tmpl);
        CHECK(dir != nullptr);
        const std::string root = dir ? dir : "";
        fs::setRoot(root);
        CHECK(loadSteamGridKey().empty() && otherSteamGridKey(root).key.empty() && !fs::exists("/config/HeliumNX/steamgriddb.txt"));
        CHECK(std::system(("mkdir -p " + root + "/config/SwitchU && echo '{\"steamGridDbApiKey\": \"" + key + "\"}' > " + root + "/config/SwitchU/settings.json").c_str()) == 0);
        const OtherKey other = otherSteamGridKey(root);
        CHECK(other.key == key && other.from == "SwitchU" && loadSteamGridKey().empty() && !fs::exists("/config/HeliumNX/steamgriddb.txt"));
        CHECK(saveSteamGridKey(other.key) && loadSteamGridKey() == key);
        CHECK(std::system(("rm -r " + root).c_str()) == 0);
    }
    CHECK(findSteamGridKey("sgdb=" + key + "0").empty() && findSteamGridKey("sgdb=1234").empty());
    CHECK(urlEncode("Black Ops III & more/\xC3\xA9") == "Black%20Ops%20III%20%26%20more%2F%C3%A9");
    CHECK(isSteamGridUrl("https://cdn2.steamgriddb.com/grid/a.png") && isSteamGridUrl("https://steamgriddb.com/x"));
    CHECK(!isSteamGridUrl("http://cdn2.steamgriddb.com/a") && !isSteamGridUrl("https://evilsteamgriddb.com/a"));
    CHECK(!isSteamGridUrl("https://steamgriddb.com@evil.com/a") && !isSteamGridUrl("https://evil.com/steamgriddb.com"));
    std::vector<GridGame> games;
    CHECK(parseGridSearch(R"({"success":true,"data":[{"id":2254,"name":"X"},{"id":3}]})", games) && games.size() == 2 && games[0].id == 2254);
    CHECK(!parseGridSearch(R"({"success":true,"data":[]})", games) && !parseGridSearch("no", games));
    const std::vector<GridGame> cod {{1, "Call of Duty: Black Ops III"}, {2, "Black Ops"}, {3, "Call of Duty\xC2\xAE: Black Ops II - Zombies"},
                                     {4, "Call of Duty: Black Ops 2"}};
    auto m = matchGames("Black Ops II", cod);
    CHECK(m.size() == 2 && m[0].id == 4 && m[1].id == 3);
    CHECK(matchGames("Black Ops IV", cod).empty());
    m = matchGames("Black Ops II", {{8, "Plutonium: Black Ops II - Zombies"}, {9, "Call of Duty: Black Ops II"}});
    CHECK(m.size() == 2 && m[0].id == 9);
    // The same name twice: the year says which one. Without a year both, as SteamGridDB has them.
    const std::vector<GridGame> nfs {{1, "Need for Speed: Most Wanted 5-1-0", 2005}, {2, "Need for Speed: Most Wanted", 2012}, {3, "Need for Speed: Most Wanted U", 2012},
                                     {4, "Need for Speed: Most Wanted", 2005}, {5, "Need for Speed", 2015}};
    m = matchGames("Need for Speed Most Wanted 2005", nfs);
    CHECK(m.size() == 1 && m[0].id == 4);
    m = matchGames("Need for Speed: Most Wanted (2012)", nfs);
    CHECK(m.size() == 2 && m[0].id == 2 && m[1].id == 3);
    m = matchGames("Need for Speed Most Wanted", nfs);
    CHECK(m.size() == 3 && m[0].id == 2 && m[1].id == 4);
    m = matchGames("Need for Speed Most Wanted 1999", nfs);  // no such year: all of that name
    CHECK(m.size() == 3);
    CHECK(matchGames("2048", nfs).empty());
    m = matchGames("Cyberpunk 2077", {{6, "Cyberpunk 2077", 2020}, {7, "Cyberpunk", 2077}});
    CHECK(m.size() == 1 && m[0].id == 6);
    std::vector<GridGame> dated;
    CHECK(parseGridSearch(R"({"success":true,"data":[{"id":4,"name":"X","release_date":1132012800},{"id":5,"name":"Y","release_date":null}]})", dated) &&
          dated.size() == 2 && dated[0].year == 2005 && dated[1].year == 0);

    // A part of a background: the name says which, and of what.
    PictureCut cut;
    std::string base;
    CHECK(cutName("sgdb-back-12.jpg", {125, 40, 1000}) == "cut-125-0040-1000-sgdb-back-12.jpg.jpg");
    CHECK(parseCutName("cut-125-0040-1000-sgdb-back-12.jpg.jpg", base, cut) && base == "sgdb-back-12.jpg" && cut == PictureCut({125, 40, 1000}));
    CHECK(!parseCutName("cut-999-0040-1000-a.jpg", base, cut) && !parseCutName("cut-125-0040-1000-.jpg", base, cut) && !parseCutName("cut-1x5-0040-1000-a.jpg", base, cut));
    CHECK(isPictureFile("a.jpg") && isPictureFile("covers/a.jpg") && folderOf("covers/a.jpg") == "covers/" && folderOf("a.jpg").empty());
    for (const char* bad : {"", "covers/", "/a.jpg", "other/a.jpg", "covers/../a.jpg", "../covers/a.jpg", "covers//a.jpg", "covers/icons/a.jpg", "covers\\a.jpg"}) CHECK(!isPictureFile(bad));
    CHECK(!parseCutName("mine.jpg", base, cut) && isPlainFileName(cutName(std::string(199, 'a'), {})));
    Pixels wide {40, 10, std::vector<uint8_t>(1600, 255)};
    for (int y = 0; y < 10; ++y)
        for (int x = 0; x < 20; ++x) wide.rgba[size_t(y * 40 + x) * 4] = 0;  // the left half
    const Pixels leftEnd = cropTo(wide, 16, 9, 0, 0.5f), rightEnd = cropTo(wide, 16, 9, 1, 0.5f), closer = cropTo(wide, 8, 5, 0, 0, 2);
    CHECK(leftEnd.rgba[0] == 0 && rightEnd.rgba[0] == 255 && closer.w == 8 && closer.h == 5 && closer.rgba[0] == 0);

    // Names of the user's own.
    std::vector<AppEntry> named(2);
    named[0].name = "Alpha", named[0].nroPath = "/switch/a.nro", named[1].name = "Beta", named[1].nroPath = "/switch/b.nro";
    applyNames(named, {{"nro:/switch/a.nro", "Zulu"}});
    CHECK(named[0].name == "Beta" && named[1].name == "Zulu" && named[1].realName() == "Alpha" && named[0].realName() == "Beta");
    applyNames(named, {{"nro:/switch/a.nro", "Yankee"}});
    CHECK(named[1].name == "Yankee" && named[1].realName() == "Alpha");
    applyNames(named, {});
    CHECK(named[0].name == "Alpha" && named[0].ownName.empty());
    LookStore own, back;
    own.items["nro:/switch/a.nro"].name = "Zulu \"1\"", own.items["nro:/switch/a.nro"].game = 4, own.items["nro:/switch/a.nro"].gameName = "Most Wanted";
    CHECK(parseLooks(serializeLooks(own), back) && back.items == own.items && back.names().size() == 1);
    ArtIndex backs, backsRead;
    backs["x"].hero = true, backs["x"].backId = 77;
    CHECK(parseArt(serializeArt(backs), backsRead) && backsRead["x"].backId == 77);
    m = matchGames("GTA V", {{5, "Grand Theft Auto IV"}, {6, "Grand Theft Auto V"}});
    CHECK(m.size() == 1 && m[0].id == 6);
    m = matchGames("Assassin's Creed\xC2\xAE III", {{7, "Assassin\xE2\x80\x99s Creed III"}});
    CHECK(m.size() == 1);
    CHECK((searchNames("Black Ops II Zombies") == std::vector<std::string> {"Black Ops II Zombies", "Black Ops II"}));
    CHECK(searchNames("Naughty Bear").size() == 1 && searchNames("").size() == 1);
    std::vector<GridPicture> g;
    int total = 0;
    CHECK(parseGrids(R"({"success":true,"total":2,"data":[
        {"id":80,"width":512,"height":512,"url":"https://cdn2.steamgriddb.com/grid/a.png","thumb":"https://cdn2.steamgriddb.com/thumb/a.jpg"},
        {"id":81,"width":512,"height":512,"url":"https://elsewhere.com/a.png","thumb":"https://elsewhere.com/a.jpg"}]})", GridPicture::Kind::Grid, g, total) && total == 2);
    CHECK(g.size() == 1 && g[0].id == 80 && g[0].width == 512);
}

// The whole search against a made-up SteamGridDB.
static void testGridSearch() {
    const std::string root = "/tmp/heliumnx-test-grid-" + std::to_string(getpid());
    CHECK(std::system(("mkdir -p " + root + "/config/HeliumNX && echo 0123456789abcdef0123456789abcdef > " + root + "/config/HeliumNX/steamgriddb.txt").c_str()) == 0);
    fs::setRoot(root);
    std::atomic<int> failures {0};
    std::atomic<bool> slow {false};
    http::fakeNet = [&](const std::string& url, bool withKey) {
        if (withKey != url.starts_with("https://www.steamgriddb.com/api/")) ++failures;  // the key goes to the API only
        if (slow) usleep(30000);
        std::string body;
        auto has = [&](const char* s) { return url.find(s) != std::string::npos; };
        auto one = [](int id, int w, int h) {
            const std::string n = std::to_string(id);
            return "{\"id\":" + n + ",\"width\":" + std::to_string(w) + ",\"height\":" + std::to_string(h) +
                   ",\"url\":\"https://cdn2.steamgriddb.com/" + n + ".png\",\"thumb\":\"https://cdn2.steamgriddb.com/t" + n + ".jpg\"}";
        };
        if (has("autocomplete/Black%20Ops%20II%20Zombies")) body = R"({"success":true,"data":[]})";
        else if (has("autocomplete/Black%20Ops%20II"))
            body = R"({"success":true,"data":[{"id":1,"name":"Call of Duty: Black Ops III"},{"id":2,"name":"Call of Duty: Black Ops II"}]})";
        else if (has("grids/game/2?") && has("dimensions=")) body = R"({"success":true,"total":1,"data":[)" + one(11, 512, 512) + "]}";
        else if (has("grids/game/2?") && has("page=0")) body = R"({"success":true,"total":51,"data":[)" + one(10, 600, 900) + "," + one(11, 512, 512) + "]}";
        else if (has("grids/game/2?") && has("page=1")) body = R"({"success":true,"total":51,"data":[)" + one(12, 920, 430) + "]}";
        else if (has("logos/game/2?")) body = R"({"success":true,"total":1,"data":[)" + one(10, 900, 200) + "]}";
        else if (has("icons/game/2?")) body = R"({"success":true,"data":[)" + one(10, 256, 256) + "]}";
        else if (has("cdn2")) body = "\x89PNG........";
        else return http::Response {404, {}};
        return http::Response {200, {body.begin(), body.end()}};
    };
    {
        SteamGrid grid({});
        auto wait = [&](auto&& until) {
            for (int i = 0; i < 500 && !until(); ++i) usleep(10000);
        };
        // Everything of the game, square ones first; the previews only of what is asked for.
        grid.search("Black Ops II Zombies");
        wait([&] { return grid.pictureCount() == 5 && !grid.busy(); });
        const auto p = grid.pictures();
        using K = GridPicture::Kind;
        CHECK(grid.state() == SteamGrid::State::Ready && grid.gameName() == "Call of Duty: Black Ops II" && p.size() == 5);
        if (p.size() == 5)
            CHECK(p[0].id == 11 && p[1].id == 10 && p[1].kind == K::Icon && p[2].id == 10 && p[2].kind == K::Grid && p[3].id == 12 &&
                  p[4].kind == K::Logo && p[4].game == "Call of Duty: Black Ops II");
        CHECK(grid.takeThumbs().empty());
        slow = true;
        grid.want({p[1], p[2], p[4]});
        std::string name;
        bool ok = false;
        grid.download(p[1]);  // a pick while the previews load: they still come
        std::set<int64_t> keys;
        auto take = [&] {
            for (const auto& t : grid.takeThumbs()) CHECK(!t.data.empty() && keys.insert(t.key).second);
        };
        wait([&] { return grid.finished(name, ok); });
        CHECK(ok && name == "sgdb-icon-10.png");
        wait([&] { return take(), keys.size() == 3; });
        CHECK((keys == std::set<int64_t> {p[1].key(), p[2].key(), p[4].key()}));
        keys.clear();
        grid.forget(p[2].key());  // scrolled away and back
        grid.want({p[1], p[2]});
        wait([&] { return take(), keys.size() == 1; });
        CHECK(keys.contains(p[2].key()));
        wait([&] { return !grid.busy(); });
        CHECK(!grid.busy());
        // The console sleeps: what is asked for waits until it is awake again.
        keys.clear();
        grid.rest(true);
        grid.forget(p[4].key());
        grid.want({p[1], p[2], p[4]});
        usleep(80000);
        take();
        CHECK(keys.empty());
        grid.rest(false);
        wait([&] { return take(), keys.size() == 1; });
        CHECK(keys.contains(p[4].key()));
        grid.search("Something Else");
        wait([&] { return grid.state() != SteamGrid::State::Working; });
        CHECK(grid.state() == SteamGrid::State::NotFound && grid.pictures().empty());
    }
    CHECK(failures == 0);
    http::fakeNet = nullptr;
    CHECK(std::system(("rm -r " + root).c_str()) == 0);
}

// A picture whose colour tells where a pixel came from: red grows to the right, green down.
static Pixels ramp(int w, int h) {
    Pixels p {w, h, std::vector<uint8_t>(size_t(w) * size_t(h) * 4)};
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            uint8_t* c = &p.rgba[(size_t(y) * size_t(w) + size_t(x)) * 4];
            c[0] = uint8_t(x * 255 / w), c[1] = uint8_t(y * 255 / h), c[2] = 0, c[3] = 255;
        }
    return p;
}

static void testPixels() {
    const Pixels wide = ramp(400, 100);
    Pixels c = cropTo(wide, 100, 100, 0);
    CHECK(c.w == 100 && c.h == 100 && c.rgba[0] < 5 && c.rgba[99 * 4] < 80);  // the left end
    c = cropTo(wide, 100, 100, 1);
    CHECK(c.w == 100 && c.rgba[0] > 180 && c.rgba[99 * 4] > 245);  // the right end
    c = cropTo(ramp(40, 20), 400, 400);  // never larger than it was
    CHECK(c.w == c.h && c.w <= 20 && c.w > 0);
    c = fitInto(wide, 200, 200);
    CHECK(c.w == 200 && c.h == 50);
    c = fitSquare(wide, 64);
    CHECK(c.w == 64 && c.h == 64 && c.rgba[3] == 0 && c.rgba[(32 * 64 + 32) * 4 + 3] == 255);
    Pixels logo {50, 50, std::vector<uint8_t>(50 * 50 * 4)};
    for (int y = 20; y < 30; ++y)
        for (int x = 10; x < 40; ++x) logo.rgba[size_t(y * 50 + x) * 4 + 3] = 255;
    c = trimClear(logo);
    CHECK(c.w == 30 && c.h == 10);
    trimClear(Pixels {8, 8, std::vector<uint8_t>(8 * 8 * 4)});  // all clear: must not crash
    // A logo that a phone saved as a JPEG: a white ring with a black heart, on black.
    for (const uint8_t back : {uint8_t(0), uint8_t(255)}) {
        Pixels ring {40, 40, std::vector<uint8_t>(size_t(40 * 40 * 4), 255)};
        const auto at = [&](int x, int y) { return &ring.rgba[(size_t(y) * 40 + size_t(x)) * 4]; };
        for (int y = 0; y < 40; ++y)
            for (int x = 0; x < 40; ++x) {
                const bool in = x >= 8 && x < 32 && y >= 8 && y < 32, heart = x >= 16 && x < 24 && y >= 16 && y < 24;
                std::fill_n(at(x, y), 3, in && !heart ? uint8_t(255 - back) : back);
            }
        const Pixels before = ring;
        Pixels saved = decodePicture(reinterpret_cast<const uint8_t*>(toJpeg(ring, 90).data()), toJpeg(ring, 90).size());
        clearBackground(saved);
        ring = saved;
        CHECK(at(0, 0)[3] == 0 && at(39, 20)[3] == 0 && at(4, 4)[3] == 0);
        CHECK(at(12, 12)[3] == 255 && at(20, 20)[3] == 255 && std::abs(int(at(20, 20)[0]) - back) < 20);
        Pixels clear = before;
        clear.rgba[3] = 0;  // it has see-through parts: as it is
        const Pixels same = clear;
        clearBackground(clear);
        CHECK(clear.rgba == same.rgba);
    }
    Pixels photo {40, 40, std::vector<uint8_t>(size_t(40 * 40 * 4), 255)};
    for (size_t i = 0; i < photo.rgba.size(); i += 4) photo.rgba[i] = uint8_t(i / 4 % 40 * 6);  // no plain background
    const Pixels whole = photo;
    clearBackground(photo);
    CHECK(photo.rgba == whole.rgba);
    Pixels b = ramp(64, 64);
    blur(b, 8);
    CHECK(b.w == 64 && b.rgba.size() == 64u * 64 * 4 && b.rgba[3] == 255);
    const std::string png = toPng(wide), jpg = toJpeg(wide, 90);
    c = decodePicture(reinterpret_cast<const uint8_t*>(png.data()), png.size());
    CHECK(c.w == 400 && c.h == 100 && c.rgba == wide.rgba);
    c = decodePicture(reinterpret_cast<const uint8_t*>(jpg.data()), jpg.size());
    CHECK(c.w == 400 && c.h == 100);
    decodePicture(reinterpret_cast<const uint8_t*>(png.data()), png.size() / 3);  // cut off: must not crash
    CHECK(decodePicture(nullptr, 0).empty() && toPng({}).empty() && cropTo({}, 10, 10).empty() && fitInto({}, 10, 10).empty());
    CHECK(memoryFor(1024) && !memoryFor(size_t(1) << 60));  // no memory: skipped, not the end of the program (issue 32)
    const float f = busiestX(wide, 100, 100);
    CHECK(f >= 0 && f <= 1);
}

// Backgrounds, covers and logos against a made-up SteamGridDB.
static void testArt() {
    const std::string root = "/tmp/heliumnx-test-art-" + std::to_string(getpid());
    CHECK(std::system(("mkdir -p " + root + "/config/HeliumNX").c_str()) == 0);
    fs::setRoot(root);
    std::atomic<int> calls {0}, leaks {0};
    std::atomic<bool> offline {false};
    const std::string hero = toJpeg(ramp(1920, 620), 85), cover = toPng(ramp(600, 900)), logo = toPng(ramp(900, 300));
    http::fakeNet = [&](const std::string& url, bool withKey) {
        ++calls;
        if (withKey != url.starts_with("https://www.steamgriddb.com/api/")) ++leaks;
        if (offline) return http::Response {};
        auto has = [&](const char* s) { return url.find(s) != std::string::npos; };
        auto one = [](const char* n) {
            const std::string file = std::string("https://cdn2.steamgriddb.com/") + n;
            return R"({"success":true,"total":1,"data":[{"id":1,"width":9,"height":9,"url":")" + file + R"(","thumb":")" + file + "\"}]}";
        };
        std::string body;
        if (has("autocomplete/Naughty%20Bear")) body = R"({"success":true,"data":[{"id":7,"name":"Naughty Bear"}]})";
        else if (has("autocomplete/")) body = R"({"success":true,"data":[]})";
        else if (has("heroes/game/7")) body = one("hero.jpg");
        else if (has("grids/game/7")) body = one("cover.png");
        else if (has("logos/game/7")) body = one("logo.png");
        else if (has("cdn2") && has("hero")) body = hero;
        else if (has("cdn2") && has("cover")) body = cover;
        else if (has("cdn2") && has("logo")) body = logo;
        else return http::Response {404, {}};
        return http::Response {200, {body.begin(), body.end()}};
    };
    auto wait = [](auto&& until) {
        for (int i = 0; i < 800 && !until(); ++i) usleep(10000);
        return until();
    };
    const std::vector<ArtStore::Ask> asks {{"game:1", "Naughty Bear", true}, {"nro:/tool.nro", "Daybreak", false}, {"game:2", "Unknown Game", true}};
    {
        ArtStore art(root, {});
        art.load();
        art.want(asks);
        usleep(30000);
        CHECK(calls == 0);  // off until it is turned on
        art.setEnabled(true);
        CHECK(wait([&] { return art.needsKey(); }) && calls == 0);
        CHECK(fs::writeFileAtomic("/config/HeliumNX/steamgriddb.txt", "0123456789abcdef0123456789abcdef\n"));
        art.retry();
        CHECK(wait([&] { return art.status() == "1 of 3 apps have art"; }) && !art.needsKey());
        CHECK(art.poll() && !art.poll());
        const std::string h = art.file("game:1", ArtKind::Hero);
        CHECK(!h.empty() && !art.file("game:1", ArtKind::Cover).empty() && !art.file("game:1", ArtKind::Logo).empty());
        CHECK(art.file("nro:/tool.nro", ArtKind::Hero).empty() && art.file("game:2", ArtKind::Cover).empty());
        std::ifstream f(h, std::ios::binary);
        const std::string data {std::istreambuf_iterator<char>(f), {}};
        const Pixels p = decodePicture(reinterpret_cast<const uint8_t*>(data.data()), data.size());
        CHECK(std::abs(p.w * 720 / 1280 - p.h) <= 1 && p.w <= 1280 && p.h > 600);  // 16:9, never blown up
        // Again, without the internet: what is there stays.
        offline = true;
        const int before = calls;
        art.refresh("");
        CHECK(wait([&] { return calls > before; }));
        usleep(50000);
        CHECK(fs::exists(h.substr(root.size())) && art.file("game:1", ArtKind::Hero) == h);
        offline = false;
        const uint64_t tried = art.index().at("game:1").tried;
        art.refresh("game:1");
        CHECK(wait([&] { art.poll(); return art.index().at("game:1").tried != tried; }));
        CHECK(art.file("game:1", ArtKind::Logo) != "");
        CHECK(wait([&] { return art.status() == "1 of 3 apps have art"; }));
        // The console sleeps: nothing is asked, and it goes on afterwards.
        art.rest(true);
        usleep(30000);
        const int asleep = calls;
        art.refresh("game:1");
        usleep(80000);
        CHECK(calls == asleep && !art.busy());
        CHECK(art.status() == "Paused while a game is open, 1 of 3 apps have art");
        art.rest(false);
        CHECK(wait([&] { return calls > asleep && art.status() == "1 of 3 apps have art"; }));
    }
    const int before = calls;
    {   // the next start: nothing to fetch
        ArtStore art(root, {});
        art.load();
        art.setEnabled(true);
        art.want(asks);
        usleep(80000);
        CHECK(calls == before && !art.file("game:1", ArtKind::Cover).empty());
    }
    {   // a new key while the old one is being used: the next request has the new one, and "no" to the old one is not about it
        const std::string oldKey(32, 'a'), newKey(32, 'b');
        std::atomic<bool> asked {false}, go {false}, onlyNew {true};
        std::atomic<int> withNew {0};
        const auto net = http::fakeNet;
        http::fakeNet = [&](const std::string& url, bool withKey) {
            if (!withKey) return net(url, withKey);
            if (http::fakeKey == oldKey) {
                if (asked) onlyNew = false;
                asked = true;
                while (!go) usleep(1000);
                return http::Response {401, {}};
            }
            ++withNew;
            return net(url, withKey);
        };
        CHECK(fs::writeFileAtomic("/config/HeliumNX/steamgriddb.txt", oldKey + "\n"));
        ArtStore art(root, {});
        art.load();
        art.setEnabled(true);
        art.want(asks);
        art.refresh("");
        CHECK(wait([&] { return asked.load(); }));
        CHECK(fs::writeFileAtomic("/config/HeliumNX/steamgriddb.txt", newKey + "\n"));
        art.retry();
        go = true;
        CHECK(wait([&] { return withNew > 2 && art.status() == "1 of 3 apps have art"; }) && onlyNew && !art.needsKey());
    }
    {   // the site had no result for any game: asked again after hours, not after a month
        const auto net = http::fakeNet;
        std::atomic<int> searches {0};
        http::fakeNet = [&](const std::string&, bool) {
            ++searches;
            const std::string none = R"({"success":true,"data":[]})";
            return http::Response {200, {none.begin(), none.end()}};
        };
        std::vector<ArtStore::Ask> games;
        for (int i = 0; i < 6; ++i) games.push_back({"game:" + std::to_string(i), "Portal " + std::to_string(i + 2), true});
        const auto searchesAfter = [&](uint64_t hours, bool oneHasArt) {
            ArtIndex old;
            for (const auto& g : games) old[g.key].tried = uint64_t(std::time(nullptr)) - hours * 3600;
            if (oneHasArt) old["game:0"].cover = true;
            CHECK(fs::writeFileAtomic("/config/HeliumNX/art/art.json", serializeArt(old)));
            searches = 0;
            ArtStore art(root, {});
            art.load();
            art.setEnabled(true);
            art.want(games);
            usleep(150000);
            return searches.load();
        };
        CHECK(searchesAfter(1, false) == 0);
        CHECK(searchesAfter(4, false) == 6);  // once each, then quiet
        CHECK(searchesAfter(4, true) == 0);   // the site works: these games are just not there
        CHECK(searchesAfter(31 * 24, true) == 5);
        http::fakeNet = net;
    }
    CHECK(leaks == 0);
    ArtIndex index;
    CHECK(!parseArt("{", index) && !parseArt("[]", index));
    http::fakeNet = nullptr;
    CHECK(std::system(("rm -r " + root).c_str()) == 0);
}

static std::string ask(int port, const std::string& request) {  // as a browser on the network would
    const int fd = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in a {};
    a.sin_family = AF_INET, a.sin_port = htons(uint16_t(port)), a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    std::string got;
    if (connect(fd, reinterpret_cast<const sockaddr*>(&a), sizeof a) == 0) {
        for (size_t i = 0; i < request.size(); i += 40) {  // in pieces
            const std::string part = request.substr(i, 40);
            if (send(fd, part.data(), part.size(), MSG_NOSIGNAL) < 0) break;
            usleep(1000);
        }
        char b[1024];
        for (ssize_t n; (n = recv(fd, b, sizeof b, 0)) > 0;) got.append(b, size_t(n));
    }
    close(fd);
    return got;
}

static void testPhonePage() {
    const std::string good = "0123456789abcdef0123456789abcdef";
    CHECK(cleanSteamGridKey(" " + good + "\r\n") == good && cleanSteamGridKey(good + "0").empty() && cleanSteamGridKey("").empty() && cleanSteamGridKey("hello").empty());
    CHECK(cleanSteamGridKey(good.substr(1) + "z").empty());
    auto post = [](const std::string& path, const std::string& body) {
        return "POST " + path + " HTTP/1.1\r\nHost: x\r\ncontent-LENGTH: " + std::to_string(body.size()) + "\r\n\r\n" + body;
    };
    auto get = [](const std::string& path, const std::string& more = {}) { return "GET " + path + " HTTP/1.1\r\nHost: x\r\n" + more + "\r\n"; };
    const PhoneJob forKey;
    auto answer = [&](const std::string& r) { return phoneAnswer(r, "abc", forKey); };
    // How much of it is there?
    const std::string whole = post("/abc", "key=" + good);
    for (size_t i = 0; i < whole.size(); ++i) CHECK(phoneRequestSize(std::string_view(whole).substr(0, i), "abc", forKey) == 0);
    CHECK(phoneRequestSize(whole, "abc", forKey) == int(whole.size()) && phoneRequestSize(whole + "more", "abc", forKey) == int(whole.size()));
    CHECK(phoneRequestSize(post("/abc", std::string(600, 'a')), "abc", forKey) == -1 && phoneRequestSize(std::string(9000, 'a'), "abc", forKey) == -1);
    for (const char* n : {"-1", "99999999999", "x", "", "1 2"}) CHECK(phoneRequestSize(std::string("POST / HTTP/1.1\r\nContent-Length: ") + n + "\r\n\r\n", "abc", forKey) == -1);
    // Only the address with the random part answers, and nothing repeats the key.
    CHECK(answer(get("/abc")).text.starts_with("HTTP/1.1 200") && answer(get("/abc")).key.empty());
    for (const char* path : {"/", "/abcd", "/ab", "/favicon.ico", "abc", "/abc/send", "/abc/0", "/abc/../x"}) {
        CHECK(answer(post(path, "key=" + good)).text.starts_with("HTTP/1.1 404") && answer(post(path, "key=" + good)).key.empty());
        CHECK(answer(get(path)).text.find("<form") == std::string::npos);
    }
    CHECK(phoneAnswer(post("/", "key=" + good), "", forKey).text.starts_with("HTTP/1.1 404"));
    CHECK(answer("PUT /abc HTTP/1.1\r\n\r\n").text.starts_with("HTTP/1.1 405"));
    for (const char* junk : {"", "GET", "GET ", " ", "\r\n\r\n"}) CHECK(answer(junk).text.starts_with("HTTP/1.1 400"));
    CHECK(answer(whole).text.find(good) == std::string::npos && answer(whole).key == good);
    CHECK(answer(post("/abc", "a=b&key=%20" + good + "+%0D%0A&c")).key == good);
    for (const char* body : {"", "key", "key=", "key=hello", "key=%", "key=%4", "nokey=0123456789abcdef0123456789abcdef", "key=<script>"}) {
        const PhoneReply r = answer(post("/abc", body));
        CHECK(r.key.empty() && r.text.find("That is not a key") != std::string::npos && r.text.find("<script") == std::string::npos);
    }

    // Pictures: to the phone and back.
    const std::string root = "/tmp/heliumnx-test-phone-" + std::to_string(getpid());
    CHECK(std::system(("mkdir -p " + root + "/atmosphere/crash_reports && printf 0123456789 > " + root + "/a.jpg && head -c 200000 /dev/urandom > " + root + "/b.mp4").c_str()) == 0);
    PhoneJob job;
    job.kind = PhoneJob::Kind::Pictures;
    job.files = {{root + "/a.jpg", {}, "one.jpg", "2026-12-24 <1>", false}, {root + "/b.mp4", {}, "two.mp4", "2026-12-23", true}, {root + "/gone.jpg", {}, "gone.jpg", "x", false}};
    job.sendAs = "the cover of A & B";
    auto pic = [&](const std::string& r) { return phoneAnswer(r, "abc", job); };
    const std::string page = pic(get("/abc")).text;
    CHECK(page.find("<script nonce=\"abc\">") != std::string::npos && page.find("script-src 'nonce-abc'") != std::string::npos && page.find("A &amp; B") != std::string::npos);
    CHECK(page.find("&lt;1&gt;") != std::string::npos && page.find(root) == std::string::npos && page.find("On your Switch now") == std::string::npos);
    PhoneReply r = pic(get("/abc/0"));
    CHECK(r.text.starts_with("HTTP/1.1 200") && r.text.find("image/jpeg") != std::string::npos && r.file == root + "/a.jpg" && r.from == 0 && r.size == 10);
    r = pic(get("/abc/1/save", "Range: bytes=5-9\r\n"));
    CHECK(r.text.starts_with("HTTP/1.1 206") && r.text.find("filename*=UTF-8''two.mp4") != std::string::npos && r.text.find("Content-Range: bytes 5-9/200000") != std::string::npos && r.from == 5 && r.size == 5);
    struct { const char* range; uint64_t from, size; } parts[] = {{"bytes=8-", 8, 2}, {"bytes=-3", 7, 3}, {"bytes=2-99", 2, 8}, {"bytes=-99", 0, 10}, {"bytes=9-9", 9, 1}};
    for (const auto& c : parts) {
        r = pic(get("/abc/0", std::string("range: ") + c.range + "\r\n"));
        CHECK(r.text.starts_with("HTTP/1.1 206") && r.from == c.from && r.size == c.size);
    }
    for (const char* bad : {"bytes=10-", "bytes=5-2", "bytes=-", "bytes=-0", "bytes=1-2,4-5", "x=1-2", "bytes=a-b", "bytes=9999999999999999999-"}) {
        r = pic(get("/abc/0", std::string("Range: ") + bad + "\r\n"));
        CHECK(r.text.starts_with("HTTP/1.1 200") && r.from == 0 && r.size == 10);
    }
    for (const char* path : {"/abc/2", "/abc/3", "/abc/99999999", "/abc/-1", "/abc/0/x", "/abc/a", "/abc/../a.jpg", "/abc//etc/passwd", "/abc/save"}) CHECK(pic(get(path)).text.starts_with("HTTP/1.1 4") && pic(get(path)).file.empty());
    Pixels px {64, 36, std::vector<uint8_t>(64 * 36 * 4, 200)};
    const std::string jpeg = toJpeg(px, 85);
    CHECK(phoneRequestSize(post("/abc/send", std::string(1000000, 'a')), "abc", job) > 1000000 && phoneRequestSize(post("/abd/send", std::string(1000000, 'a')), "abc", job) == -1);
    CHECK(phoneRequestSize("POST /abc/send HTTP/1.1\r\nContent-Length: 4194305\r\n\r\n", "abc", job) == -1);
    CHECK(pic(post("/abc/send", jpeg)).picture == jpeg && pic(post("/abc/send", toPng(px))).picture == toPng(px));
    for (const std::string& bad : {std::string(), std::string("hello"), jpeg.substr(0, 20), std::string("GIF89a....")}) CHECK(pic(post("/abc/send", bad)).text.starts_with("HTTP/1.1 415") && pic(post("/abc/send", bad)).picture.empty());
    CHECK(pic(post("/abc", "key=" + good)).key.empty());
    job.sendAs.clear();
    CHECK(pic(post("/abc/send", jpeg)).text.starts_with("HTTP/1.1 404") && pic(get("/abc")).text.find("<script") == std::string::npos);
    for (int i = 0; i < 60; ++i) job.files.push_back(job.files[0]);
    job.chosen = 40;
    CHECK(pic(get("/abc")).text.find("On your Switch now") != std::string::npos && pic(get("/abc")).text.find("?page=1") != std::string::npos);
    CHECK(pic(get("/abc?page=2")).text.find("?page=3") == std::string::npos && pic(get("/abc?page=99")).text == pic(get("/abc?page=2")).text && pic(get("/abc?page=-5")).text == pic(get("/abc")).text);

    // A report.
    const ReportFacts facts {"0.9.3", "21.0.1", "1.10.0 (a&b)", true, false};
    CHECK(std::system(("echo old > " + root + "/atmosphere/crash_reports/1.log && touch -d '9 days ago' " + root + "/atmosphere/crash_reports/1.log").c_str()) == 0);
    const auto now = int64_t(std::time(nullptr));
    PhoneJob report = reportJob(root, facts, "line <1>\n", now);
    CHECK(report.files.size() == 1 && report.form.ends_with("&version=0.9.3&firmware=21.0.1&atmosphere=1.10.0%20%28a%26b%29&opened=As%20the%20HOME%20menu"));
    CHECK(std::system(("echo new > " + root + "/atmosphere/crash_reports/2.log").c_str()) == 0);
    report = reportJob(root, facts, "line <1>\n", now);
    CHECK(report.files.size() == 2 && report.files[1].path.ends_with("/2.log"));
    r = phoneAnswer(get("/abc/0/save"), "abc", report);
    CHECK(r.text.find("text/plain") != std::string::npos && r.text.ends_with("\r\n\r\nline <1>\n") && r.file.empty() && r.size == 0);
    CHECK(phoneAnswer(get("/abc"), "abc", report).text.find("template=problem.yml&amp;version=0.9.3") != std::string::npos);
    CHECK(reportJob("/nowhere", {}, "", now).files.empty() && reportForm({}).ends_with("problem.yml"));

    // For real.
    PhoneLink phone;
    auto open = [&](const PhoneJob& what) {
        phone.start(what, {});
        for (int i = 0; i < 300 && phone.url("127.0.0.1").empty(); ++i) usleep(10000);
        return phone.url("127.0.0.1");
    };
    std::string key;
    CHECK(phone.url("127.0.0.1").empty());
    const std::string url = open(forKey);
    CHECK(url.starts_with("http://127.0.0.1:") && phone.url("").empty());
    int port = std::atoi(url.c_str() + 17);
    std::string path = url.substr(url.rfind('/'));
    CHECK(path.size() == 7 && !phone.takeKey(key));
    const int idle = socket(AF_INET, SOCK_STREAM, 0);  // browsers open one they do not use: it must not hold up the others
    sockaddr_in a {};
    a.sin_family = AF_INET, a.sin_port = htons(uint16_t(port)), a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    CHECK(connect(idle, reinterpret_cast<const sockaddr*>(&a), sizeof a) == 0);
    CHECK(ask(port, get(path)).find("</html>") != std::string::npos);
    phone.rest();  // the console sleeps: nobody answers, and then again at the same address
    CHECK(!phone.running() && phone.url("127.0.0.1").empty() && ask(port, get(path)).empty());
    phone.rest();
    phone.wake();
    for (int i = 0; i < 300 && phone.url("127.0.0.1").empty(); ++i) usleep(10000);
    CHECK(phone.url("127.0.0.1") == url && ask(port, get(path)).find("</html>") != std::string::npos);
    phone.wake();
    CHECK(phone.url("127.0.0.1") == url);
    CHECK(ask(port, post(path, "key=nope")).find("That is not a key") != std::string::npos && !phone.takeKey(key));
    CHECK(ask(port, post(path, "key=" + good)).find("Sent") != std::string::npos);
    CHECK(phone.takeKey(key) && key == good && !phone.takeKey(key));
    phone.stop();
    close(idle);
    CHECK(phone.url("127.0.0.1").empty() && ask(port, get(path)).empty());
    job.sendAs = "x";
    const std::string second = open(job);  // another address every time
    CHECK(!second.empty() && !second.ends_with(path));
    port = std::atoi(second.c_str() + 17), path = second.substr(second.rfind('/'));
    std::ifstream f(root + "/b.mp4", std::ios::binary);
    const std::string film {std::istreambuf_iterator<char>(f), {}};
    CHECK(ask(port, get(path + "/1")).ends_with("\r\n\r\n" + film));
    std::string got;
    CHECK(ask(port, post(path + "/send", jpeg)).find("Sent") != std::string::npos && phone.takePicture(got) && got == jpeg && !phone.takePicture(got));
    for (int i = 0; i < 45; ++i) ask(port, get("/guess" + std::to_string(i)));
    for (int i = 0; i < 100 && !phone.url("127.0.0.1").empty(); ++i) usleep(10000);
    CHECK(phone.url("127.0.0.1").empty() && ask(port, get(path)).empty());  // somebody is guessing: closed
    phone.rest(), phone.wake();
    usleep(50000);
    CHECK(phone.url("127.0.0.1").empty());  // and it stays closed
    phone.stop();
    phone.wake();
    CHECK(!phone.running());
    CHECK(std::system(("rm -r " + root).c_str()) == 0);
}

static void testPlay() {
    constexpr uint64_t day = 86400, now = 1000 * day;
    auto item = [](const char* key, uint64_t last, uint64_t minutes, bool game = true) { return PlayItem {key, {minutes, 1, last}, game}; };
    std::set<std::string> shown;
    CHECK(pickGame({}, now, 7, shown) == -1 && pickGame({item("tool", 0, 0, false)}, now, 7, shown) == -1);
    const std::vector<PlayItem> all {item("today", now - 60, 100), item("tool", 0, 0, false), item("never", 0, 0), item("old", now - 300 * day, 50), item("week", now - 7 * day, 5)};
    int count[5] {};
    for (uint32_t i = 0; i < 1100; ++i) {
        shown.clear();
        ++count[pickGame(all, now, i, shown)];
    }
    CHECK(count[0] == 0 && count[1] == 0 && count[2] == 500 && count[3] == 500 && count[4] == 100);
    shown.clear();
    std::set<int> seen;
    for (uint32_t i = 0; i < 4; ++i) seen.insert(pickGame(all, now, i * 31, shown));
    CHECK(seen == std::set<int>({0, 2, 3, 4}));  // each once, today's last
    CHECK(pickGame(all, now, 3, shown) >= 0 && shown.size() == 1);
    CHECK(pickReason({}, now) == "Not played yet" && pickReason({130, 1, now - 5 * 30 * day - 5}, now) == "You played it 5 months ago, 2 h in all");
    CHECK(pickReason({5, 1, now - day}, now) == "You played it 1 day ago, 5 min in all" && pickReason({0, 1, now - 800 * day}, now) == "You played it 2 years ago" && pickReason({59, 0, 0}, now) == "59 min in all");
}

static void testSpace() {
    const std::string root = "/tmp/heliumnx-test-space-" + std::to_string(getpid());
    CHECK(std::system(("mkdir -p " + root + "/switch/port/data/deep " + root + "/switch/both && cd " + root + "/switch && head -c 100 /dev/zero > one.nro && "
                       "head -c 200 /dev/zero > port/port.nro && head -c 3000 /dev/zero > port/data/a && head -c 40000 /dev/zero > port/data/deep/b && "
                       "head -c 10 /dev/zero > both/a.nro && head -c 20 /dev/zero > both/b.NRO").c_str()) == 0);
    std::atomic<bool> stop {false};
    uint64_t n = 0;
    CHECK(homebrewSpace(root, "/switch/one.nro", stop, n) && n == 100);          // not all of /switch
    CHECK(homebrewSpace(root, "/switch/port/port.nro", stop, n) && n == 43200);  // with its data
    CHECK(homebrewSpace(root, "/switch/both/a.nro", stop, n) && n == 10);        // a shared folder
    CHECK(!homebrewSpace(root, "/switch/gone.nro", stop, n));
    stop = true;
    CHECK(!homebrewSpace(root, "/switch/port/port.nro", stop, n));

    int asked = 0;
    SpaceFinder f(root, {}, [&](uint64_t id, AppSpace& s) { return ++asked, s.console = 7, id == 1; });
    AppEntry port, game, odd;
    port.nroPath = "/switch/port/port.nro";
    game.kind = odd.kind = AppEntry::Kind::Game, game.appId = 1, odd.appId = 2;
    f.ask(&game, 1000);
    CHECK(!f.poll(1100) && !f.find(game) && f.wakeMs() > 0);  // it may only pass by
    CHECK(f.poll(1300) && f.find(game)->known && f.find(game)->console == 7 && f.wakeMs() < 0);
    CHECK(!f.poll(1400) && asked == 1);
    f.ask(&odd, 2000);
    CHECK(f.poll(2300) && !f.find(odd)->known);
    f.ask(&port, 3000);
    bool got = false;
    for (int i = 0; i < 500 && !(got = f.poll(3300)); ++i) usleep(2000);
    CHECK(got && f.find(port)->known && f.find(port)->sd == 43200 && f.wakeMs() < 0);
    f.clear();
    CHECK(!f.find(port) && f.wakeMs() > 0);
    f.poll(4000);        // counting again,
    f.ask(&game, 4001);  // but the selection moves on
    for (int i = 0; i < 500 && !f.find(game); ++i) f.poll(4300), usleep(2000);
    CHECK(f.find(game) && f.wakeMs() < 0);
    f.ask(nullptr, 5000);
    CHECK(!f.poll(6000) && f.wakeMs() < 0);
    CHECK(std::system(("rm -r " + root).c_str()) == 0);
}

static void testFixes() {
    // Pins after a rename go where their kind is.
    StartLayout l;
    l.groups = {{"My games", {{"game:01"}}}, {"Tools", {{"nro:/a"}, {"nro:/b"}}}};
    AppEntry game, app;
    game.kind = AppEntry::Kind::Game, game.appId = 0x0100000000010000;
    app.nroPath = "/switch/c.nro";
    pin(l, game);
    pin(l, app);
    CHECK(l.groups.size() == 2 && l.groups[0].tiles.size() == 2 && l.groups[1].tiles.size() == 3);
    l.groups = {{"My games", {{"game:01"}}}};
    pin(l, app);
    CHECK(l.groups.size() == 2 && l.groups[1].name == "Homebrew");
    // Saved options: default cores stay default, 4 stays 4.
    OptionsStore o;
    CHECK(parseOptions(R"({"apps":{"a":{"cores":4},"b":{"args":"x"}}})", o) && o.get("a").cores == 4 && o.get("b").cores == 0);
    HistoryStore h, h2;
    h.hosted[0x0100D2F00D5C0000] = 90;
    h.forwarders[0x05D5E871FDCAE000] = "nro:/switch/t6game/t6game.nro";
    CHECK(parseHistory(serializeHistory(h), h2) && h2.hosted == h.hosted && h2.forwarders == h.forwarders);
    HostShape s {1, 3, 36, true, 2, 4, 39}, s2;
    CHECK(parseHostShape(serializeHostShape(s), s2) && s2.launchedIn == 2 && s2.launchedCores == 4 && s2.launchedAddressSpace == 39);
    AppSettings a, b;
    a.clock12 = a.monthFirst = a.fahrenheit = a.showHidden = a.clockSeconds = true, a.addNew = false, a.hostGame = 0x0100D2F00D5C0000;
    CHECK(parseAppSettings(serializeAppSettings(a), b) && b.clock12 && b.monthFirst && b.fahrenheit && b.showHidden && !b.addNew && b.clockSeconds && b.hostGame == a.hostGame);
}

static void testClock() {
    std::tm tm {};
    tm.tm_hour = 0, tm.tm_min = 5, tm.tm_sec = 9, tm.tm_mday = 3, tm.tm_mon = 11, tm.tm_wday = 4;
    AppSettings s;
    CHECK(clockText(tm, s, true).time == "00:05" && clockText(tm, s, true).suffix.empty());
    CHECK(dateText(tm, s) == "3 December" && dayText(tm) == "Thursday" && temperatureText(51.6f, s) == "52 \xC2\xB0" "C");
    s.clock12 = s.clockSeconds = s.monthFirst = s.fahrenheit = true;
    CHECK(clockText(tm, s, true).time == "12:05:09" && clockText(tm, s, false).time == "12:05" && clockText(tm, s, true).suffix == "AM");
    tm.tm_hour = 12;
    CHECK(clockText(tm, s, false).time == "12:05" && clockText(tm, s, false).suffix == "PM");
    tm.tm_hour = 18;
    CHECK(clockText(tm, s, false).time == "6:05");
    CHECK(dateText(tm, s) == "December 3" && temperatureText(50, s) == "122 \xC2\xB0" "F");
}

static void testLaunchRules() {
    // Default options never ask for another process, whatever the app HeliumNX runs in has.
    HostShape host;
    host.programId = 7, host.cores = 4, host.addressSpace = 36;
    CHECK(needsOf({}, host).cores == 4 && needsOf({}, host).addressSpace == 36);
    LaunchOptions o;
    o.cores = 3, o.addressSpace = 39;
    CHECK(needsOf(o, host).cores == 3 && needsOf(o, host).addressSpace == 39);
    // Back from a launch: only in the very process it made.
    CHECK(!isBackFromLaunch(host, 7, 4, 36));
    host.relaunched = true, host.launchedIn = 9, host.launchedCores = 4, host.launchedAddressSpace = 39;
    CHECK(isBackFromLaunch(host, 9, 4, 39) && !isBackFromLaunch(host, 7, 4, 39) && !isBackFromLaunch(host, 9, 3, 39));
    HistoryStore h;
    h.hosted[9] = 600;
    CHECK(ownMinutes(h, 9, 60) == 50 && ownMinutes(h, 9, 5) == 0 && ownMinutes(h, 8, 60) == 60);
    // Last played: a homebrew in the game does not count (issue 24).
    constexpr uint64_t kDay = 86400;
    CHECK(ownLast(h, 8, 1000) == 1000);  // nothing ever ran in it
    h.items["nro:/a.nro"].last = 5000, h.items["game:0000000000000009"].last = 9000;
    CHECK(ownLast(h, 9, 6000) == 0 && ownLast(h, 9, 5001 + kDay) == 5001 + kDay);  // from an older HeliumNX: only what is surely its own
    h.hosted[7] = 60;
    noteRun(h, 8, 2000, 1000);
    h.pendingKey = "nro:/a.nro", h.pendingProgram = 8;
    CHECK(ownLast(h, 8, 1000) == 1000 && ownLast(h, 8, 2000) == 1000 && ownLast(h, 8, 99999) == 1000);  // it is still open
    h.pendingKey.clear(), h.runs[8].until = 3000;
    CHECK(ownLast(h, 8, 3000) == 1000 && ownLast(h, 8, 3005) == 1000);
    CHECK(ownLast(h, 8, 4000) == 4000);  // then the game itself was played
    h.pendingKey = "nro:/a.nro", h.pendingProgram = 8;  // as at a start: what comes now is not open yet
    noteRun(h, 8, 5000, 4000);
    CHECK(h.runs[8].before == 4000);
    h.runs[8].until = 5100;
    noteRun(h, 8, 6000, 5100);  // two homebrews after another
    CHECK(h.runs[8].before == 4000 && ownLast(h, 8, 6000) == 4000);
    noteRun(h, 7, 6000, 5900);
    CHECK(h.runs[7].before == 0);
    noteRun(h, 0, 6000, 1);
    CHECK(h.runs.size() == 2);
    HistoryStore again;
    CHECK(parseHistory(serializeHistory(h), again) && again.runs == h.runs);
    CHECK(parseHistory(R"({"apps":{},"runs":{"0000000000000008":[5],"9":7,"x":[1,2,3]}})", again) && again.runs.size() == 1 && again.runs[8].from == 5 && !again.runs[8].before);
    StartLayout l;
    l.groups = {{"a", {}}, {"b", {}}, {"c", {}}};
    moveGroup(l, 0, 2);
    CHECK(l.groups[0].name == "b" && l.groups[1].name == "c" && l.groups[2].name == "a");
    moveGroup(l, 2, 0);
    moveGroup(l, 5, 0);
    moveGroup(l, 0, -1);
    CHECK(l.groups[0].name == "a" && l.groups[2].name == "c");
}

static void testForwarderPaths() {
    CHECK(nroArgsFromForwarder("sdmc:/a.nro \"sdmc:/rom 1.zip\" -v\n") == "\"sdmc:/rom 1.zip\" -v");
    CHECK(nroArgsFromForwarder("\"sdmc:/a b.nro\"  x ") == "x" && nroArgsFromForwarder("sdmc:/a.nro").empty() && nroArgsFromForwarder("\"sdmc:/a b.nro").empty() && nroArgsFromForwarder("").empty());
    CHECK(nroPathFromForwarder("sdmc:/switch/a b.nro") == "/switch/a b.nro");
    CHECK(nroPathFromForwarder("\"sdmc:/switch/a.nro\"\r\nmore") == "/switch/a.nro");
    CHECK(nroPathFromForwarder("/switch/a.nro") == "/switch/a.nro" && nroPathFromForwarder("ums0:/a.nro").empty() && nroPathFromForwarder("").empty());
    // A forwarder under another name than its app: matched by what it opens.
    NroItem app;
    app.path = "/switch/Game/game.nro", app.meta.name = "Real name";
    GameInfo fwd;
    fwd.appId = 0x0500000000000001, fwd.name = "Another name", fwd.nroPath = "/switch/game/GAME.nro";
    const auto merged = buildCatalog({app}, {fwd});
    CHECK(merged.size() == 1 && merged[0].appId == fwd.appId && merged[0].nroPath == app.path);
    fwd.nroPath.clear();
    CHECK(buildCatalog({app}, {fwd}).size() == 2);
}

static void testVersions() {
    CHECK(newerVersion("1.1.3", "1.1.1") && newerVersion("1.10", "1.9") && newerVersion("v0.2.0", "0.1.9") && newerVersion("2.0", "1.99.99"));
    CHECK(newerVersion("0.9.6", "0.9.5.1") && newerVersion("0.9.5.1", "0.9.5") && !newerVersion("0.9.5", "0.9.5.1"));  // a test build
    CHECK(!newerVersion("1.0.0", "1.2.0") && !newerVersion("1.2", "1.2.0") && !newerVersion("1.2.0", "1.2"));
    // The same version, said differently (all of these are on a real card).
    CHECK(!newerVersion("4.01", "4.0.1") && !newerVersion("0.1.1.31", "0.1.131") && !newerVersion("12/02/2025", "12.02.2025"));
    CHECK(newerVersion("02/01/2026", "12.02.2025") && !newerVersion("12/02/2025", "02.01.2026"));
    // Nothing to compare.
    CHECK(!newerVersion("release2", "2.0.0") && !newerVersion("2026.04.24", "2.0.0") && !newerVersion("", "1") && !newerVersion("2", "") && !newerVersion("99999999999999999999999", "99999999999999999999998"));
}

// Another key than HeliumNX's, whose secret half the tests know.
struct TestKey {
    ReleaseKey open {};
    std::array<uint8_t, 64> secret {};
    explicit TestKey(uint8_t start) {
        std::array<uint8_t, 32> seed {};
        seed.fill(start);
        crypto_ed25519_key_pair(secret.data(), open.data(), seed.data());
    }
    std::string sign(const std::string& text) const {
        std::array<uint8_t, 64> s {};
        crypto_ed25519_sign(s.data(), secret.data(), reinterpret_cast<const uint8_t*>(text.data()), text.size());
        return toHex(s.data(), s.size()) + "\n";
    }
};

static void testSignature() {
    // Made with tools/sign_release.sh and the real key, for a file of 40 bytes: they must fit together.
    LauncherRelease r {"0.0.1", "", "9692e67b8378a6f6753f97782d458aa757e947eab2fbdf6b5c187b74561eb78f", 40, ""};
    const std::string real = "8c832c6f51853f5f5161cd30e61b7f2a1c42c53821aec4afb432828ebec90f8c2a2c9826698a745591817c36ece7e35a7b3c1e5a26403ba6627ab9428c665400";
    CHECK(isSignedBy(kReleaseKey, r, real) && isSignedBy(kReleaseKey, r, real + "\n"));
    LauncherRelease other = r;
    other.version = "0.0.2";  // an old file as a new version
    CHECK(!isSignedBy(kReleaseKey, other, real));
    other = r, other.sha256[5] = other.sha256[5] == '0' ? '1' : '0';
    CHECK(!isSignedBy(kReleaseKey, other, real) && !isSignedBy(kReleaseKey, r, "") && !isSignedBy(kReleaseKey, r, real.substr(2)));
    for (size_t i = 0; i < real.size(); i += 7) {
        std::string bad = real;
        bad[i] = bad[i] == '0' ? '1' : '0';
        CHECK(!isSignedBy(kReleaseKey, r, bad));
    }
    const TestKey one(1), two(2);
    CHECK(isSignedBy(one.open, r, one.sign(signedText(r))) && !isSignedBy(one.open, r, two.sign(signedText(r))) && !isSignedBy(kReleaseKey, r, one.sign(signedText(r))));
}

static std::string releaseJson(const std::string& version, const std::string& file, const std::string& url) {
    return R"({"tag_name":")" + version + R"(","assets":[{"name":"notes.txt"},{"name":"HeliumNX.nro","size":)" + std::to_string(file.size()) + R"(,"digest":"sha256:)" +
           sha256Hex(file.data(), file.size()) + R"(","browser_download_url":")" + url + R"("},{"name":"HeliumNX.nro.sig","size":129,"browser_download_url":")" + url + R"(.sig"}]})";
}

static void testUpdates() {
    CHECK(sha256Hex("", 0) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(sha256Hex("abc", 3) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    const std::string million(1000000, 'a');
    CHECK(sha256Hex(million.data(), million.size()) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
    CHECK(md5Hex("", 0) == "d41d8cd98f00b204e9800998ecf8427e" && md5Hex("abc", 3) == "900150983cd24fb0d6963f7d28e17f72");
    CHECK(md5Hex(million.data(), million.size()) == "7707d6ae4e027c70eea2a935c2296f21");
    // In pieces of all sizes; asking in between changes nothing, and more can come after it.
    for (size_t n = 1; n < 200; n += n < 70 ? 1 : 13) {
        Sha256 s;
        Md5 m;
        for (size_t at = 0; at < 5000; at += n) {
            const size_t size = std::min(n, 5000 - at);
            s.add(million.data() + at, size), m.add(million.data() + at, size);
            if (at < 500) CHECK(s.finish() == s.finish() && m.finish() == m.finish());
        }
        const auto a = s.finish();
        const auto b = m.finish();
        CHECK(toHex(a.data(), a.size()) == sha256Hex(million.data(), 5000) && toHex(b.data(), b.size()) == md5Hex(million.data(), 5000));
    }

    std::string file(5000, 'x');
    file.replace(0x10, 4, "NRO0");
    const std::string from = "https://github.com/HolyJoey/HeliumNX/releases/download/v9.1/HeliumNX.nro";
    LauncherRelease r;
    CHECK(parseRelease(releaseJson("v9.1", file, from), r) && r.version == "9.1" && r.size == 5000 && r.signature == from + ".sig");
    CHECK(!parseRelease(releaseJson("v9.1", file, "https://example.com/HeliumNX.nro"), r) && !parseRelease(releaseJson("latest", file, from), r));
    CHECK(!parseRelease("{}", r) && !parseRelease("", r) && !parseRelease(R"({"tag_name":"v2","assets":[{"name":"HeliumNX.nro","size":5}]})", r));

    CHECK(releaseNotes("## New things\r\n\r\n- **A to Z:** a `fourth` order\r\n* see [the list](https://example.com/x)\n![p](x.png)\nPlain [1] 2*3\n\n## Install\n\nPut it there") ==
          "# New things\n- A to Z: a fourth order\n- see the list\nPlain [1] 2*3");
    CHECK(releaseNotes("").empty() && releaseNotes("## Install\nx").empty() && releaseNotes("**").empty() && releaseNotes("[a](b") == "[a](b");
    // Only the heading "Install" ends it; a link's address can have brackets, and its words marks.
    CHECK(releaseNotes("## Installer is faster\nyes\n### install \nno") == "# Installer is faster\nyes");
    CHECK(releaseNotes("see [**a** b](https://x.org/a_(b)_c) and [c](d), [1] [e](f)") == "see a b and c, [1] e" && releaseNotes("\t***x*** [[y](z)]") == "x [y]");
    std::string longNotes;
    for (int i = 0; i < 9000; ++i) longNotes += "\xC3\xA9";
    CHECK(releaseNotes(longNotes).size() == 6000 && releaseNotes("x" + longNotes).size() == 5999);
    CHECK(parseRelease(R"({"body":"## Hi\n- you",)" + releaseJson("v9.1", file, from).substr(1), r) && r.notes == "# Hi\n- you");

    auto app = [](const char* path, const char* name, const char* version) {
        AppEntry e;
        e.nroPath = path, e.name = name, e.version = version;
        return e;
    };
    const std::vector<AppEntry> apps {app("/switch/Browser.nro", "Browser", "0.4.0"), app("/switch/a/Akira.nro", "Akira", "0.6.3"), app("/switch/reload.nro", "Tool Reload", "1.0.1"),
                                      app("/switch/moved/now.nro", "OpenNOW", "0.1"), app("/switch/x/hbmenu.nro", "nx-hbmenu", "3.5.1"), app("/switch/new.nro", "New", "3.0")};
    const std::string store = R"({"packages":[{"name":"browser","title":"BrowseNX","binary":"/switch/Browser.nro","version":"0.4.1"},{"name":"akira","title":"akira","binary":"/switch/a/akira.nro","version":"1.0.9"},
        {"name":"tool","title":"Tool Overlay","binary":"/switch/reload.nro","version":"2.6.5"},{"name":"now","title":"OpenNOW","binary":"/switch/now/now.nro","version":"0.2"},
        {"name":"menu","title":"Homebrew Menu","binary":"/hbmenu.nro","version":"3.6.1"},{"name":"new","title":"New","binary":"/switch/new.nro","version":"2.0"},{"title":5},{}]})";
    std::vector<AppUpdate> found;
    CHECK(parseStore(store, apps, {}, found) && found.size() == 2);
    CHECK(found.size() == 2 && found[0].name == "Akira" && found[0].version == "1.0.9" && found[1].path == "/switch/moved/now.nro");
    // What the store noted is right even when the names differ.
    CHECK(parseStore(store, apps, {{"tool", "2.6.4"}, {"browser", "0.4.1"}}, found) && found.size() == 3 && found[2].name == "Tool Reload");
    CHECK(!parseStore("nonsense", apps, {}, found) && !parseStore(R"({"packages":3})", apps, {}, found));

    // From looking to the new file in its place.
    char dir[] = "/tmp/heliumnx-upd-XXXXXX";
    if (!mkdtemp(dir)) { CHECK(false); return; }
    const std::string root = dir;
    fs::setRoot(root);
    const std::filesystem::path own = root + Updater::kOwnFile;
    std::filesystem::create_directories(own.parent_path());
    auto put = [&](const std::string& text) { std::ofstream(own, std::ios::binary) << text; };
    auto read = [](const std::filesystem::path& p) {
        std::ifstream in(p, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), {});
    };
    put("the old one");
    const std::string there = "https://release-assets.githubusercontent.com/x";
    std::string served = file, sentTo = there;
    long gitHub = 200;
    const TestKey key(1), stranger(2);
    LauncherRelease signedOne;
    CHECK(parseRelease(releaseJson("v9.1", file, from), signedOne));
    const std::string signature = key.sign(signedText(signedOne));
    std::string servedSignature = signature;
    http::fakeNet = [&](const std::string& url, bool withKey) {
        http::Response a;
        CHECK(!withKey);
        std::string body;
        if (url.starts_with("https://api.github.com/")) a.status = gitHub, body = releaseJson("v9.1", file, from);
        else if (url == from + ".sig") a.status = servedSignature.empty() ? 404 : 200, body = servedSignature;
        else if (url == from) a.status = 302, a.location = sentTo;
        else if (url == there) a.status = 200, body = served;
        else if (url.starts_with("https://switch.cdn.")) a.status = gitHub ? 200 : 0, body = store;
        else CHECK(false);
        a.body.assign(body.begin(), body.end());
        return a;
    };
    const int64_t today = 1766500000;
    {
        Updater u(root, "0.0.1", {}, key.open);
        u.load();
        auto wait = [&] {
            bool newer = false;
            for (int i = 0; i < 5000 && u.working(); ++i) {
                bool f = false;
                u.poll(f);
                newer |= f;
                usleep(1000);
            }
            CHECK(!u.working());
            return newer;
        };
        CHECK(u.due(today, 0) && !u.hasLauncher());
        gitHub = 0;  // offline: try again later, not at once
        u.check(apps, today, 0);
        CHECK(u.working() && !wait() && u.state() == Updater::State::Failed && !u.error().empty() && !u.due(today, 1000) && u.due(today, 31 * 60 * 1000));
        ++clockJumps();
        CHECK(u.due(today, 1000));  // the clock was set: it may work now
        gitHub = 200;
        u.check(apps, today, 0);
        CHECK(wait() && u.hasLauncher() && u.info().apps.size() == 2 && !u.due(today + 60, 1u << 30) && u.due(today + 86400, 1u << 30));
        auto later = apps;
        later[1].version = "1.0.9";
        CHECK(u.apps(apps).size() == 2 && u.apps(later).size() == 1 && u.apps({}).empty());
        const std::string fresh = own.string() + ".new";
        for (const std::string& bad : {std::string(), std::string("x"), stranger.sign(signedText(signedOne)), std::string(5000, 'a')}) {
            servedSignature = bad;  // whoever made this one, it was not us
            u.download();
            wait();
            CHECK(u.state() == Updater::State::Failed && read(own) == "the old one" && !u.install() && !std::filesystem::exists(fresh));
        }
        servedSignature = signature;
        served[100] = 'y';  // damaged on the way
        u.download();
        wait();
        CHECK(u.state() == Updater::State::Failed && read(own) == "the old one" && !u.install() && !std::filesystem::exists(fresh));
        served = file, sentTo = "https://example.com/other";  // never somewhere else
        u.download();
        wait();
        CHECK(u.state() == Updater::State::Failed && read(own) == "the old one");
        sentTo = there;
        u.download();
        wait();
        CHECK(u.state() == Updater::State::Ready && read(own) == "the old one" && u.percent() >= 0);
        CHECK(u.install() && u.installed() && !u.hasLauncher() && read(own) == file && read(own.string() + ".old") == "the old one");
    }
    {
        Updater u(root, "9.1", {});  // the new one starts: nothing is left behind, and what was found is still known
        u.load();
        CHECK(!u.hasLauncher() && u.info().apps.size() == 2 && u.info().checked == today && !std::filesystem::exists(own.string() + ".old"));
        gitHub = 404;  // the release is gone
        u.check(apps, today, 0);
        for (bool f = false; u.working();) u.poll(f), usleep(1000);
        CHECK(u.state() == Updater::State::Idle && u.info().launcher.version.empty());
        u.check(apps, today, 0);  // ends while it is still looking
    }
    http::fakeNet = nullptr;
    std::filesystem::remove_all(root);
}

// A zip with stored files.
static std::string makeZip(const std::vector<std::pair<std::string, std::string>>& files) {
    auto num = [](uint64_t v, int bytes) {
        std::string o;
        for (int i = 0; i < bytes; ++i) o += char(v >> (8 * i));
        return o;
    };
    std::string out, central;
    for (const auto& [name, data] : files) {
        const std::string sizes = num(crc32(0, reinterpret_cast<const Bytef*>(data.data()), uInt(data.size())), 4) + num(data.size(), 4) + num(data.size(), 4) + num(name.size(), 2) + num(0, 2);
        central += "PK\1\2" + num(20, 2) + num(20, 2) + num(0, 2) + num(0, 2) + num(0, 4) + sizes + num(0, 2) + num(0, 2) + num(0, 2) + num(0, 4) + num(out.size(), 4) + name;
        out += "PK\3\4" + num(20, 2) + num(0, 2) + num(0, 2) + num(0, 4) + sizes + name + data;
    }
    const size_t at = out.size();
    return out + central + "PK\5\6" + num(0, 4) + num(files.size(), 2) + num(files.size(), 2) + num(central.size(), 4) + num(at, 4) + num(0, 2);
}

static Zip zipOf(std::string_view data) {
    return {data.size(), [data](uint64_t at, void* to, size_t size) {
                if (at > data.size() || data.size() - at < size) {
                    CHECK(false);  // it never asks for something outside of it
                    return false;
                }
                std::copy_n(data.data() + at, size, static_cast<char*>(to));
                return true;
            }};
}
static bool listZip(std::string_view zip, std::vector<ZipFile>& out) { return zipOf(zip).list(out); }
static bool readZip(std::string_view zip, const ZipFile& f, std::string& out) {
    out.clear();
    if (zipOf(zip).unpack(f, [&out](const void* data, size_t size) { return out.append(static_cast<const char*>(data), size), true; })) return true;
    out.clear();
    return false;
}

// Packed with deflate, larger than the pieces it is read in.
static void testPackedZip() {
    std::string text;
    for (int i = 0; text.size() < 1500000; ++i) text += std::to_string(i * 7919);
    std::string packed(compressBound(uLong(text.size())), '\0');
    z_stream s {};
    CHECK(deflateInit2(&s, 6, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY) == Z_OK);
    s.next_in = reinterpret_cast<Bytef*>(text.data()), s.avail_in = uInt(text.size());
    s.next_out = reinterpret_cast<Bytef*>(packed.data()), s.avail_out = uInt(packed.size());
    CHECK(deflate(&s, Z_FINISH) == Z_STREAM_END);
    packed.resize(s.total_out);
    deflateEnd(&s);
    CHECK(packed.size() > 300000);
    ZipFile f {"a", uint32_t(text.size()), uint32_t(packed.size()), uint32_t(crc32(0, reinterpret_cast<const Bytef*>(text.data()), uInt(text.size()))), 0, 8};
    const std::string head = std::string("PK\3\4") + std::string(26, '\0');
    std::string got;
    CHECK(readZip(head + packed, f, got) && got == text);
    int pieces = 0;
    const std::string whole = head + packed;
    CHECK(!zipOf(whole).unpack(f, [&](const void*, size_t) { return ++pieces < 3; }) && pieces == 3);  // the card is full
    ZipFile odd = f;
    odd.size -= 1;
    CHECK(!readZip(whole, odd, got));
    odd = f, odd.packed -= 10;
    CHECK(!readZip(whole, odd, got));
    odd = f, odd.crc ^= 1;
    CHECK(!readZip(whole, odd, got));
    std::string bad = whole;
    bad[200000] = char(bad[200000] ^ 0x55);
    CHECK(!readZip(bad, f, got));
}

static void testUpdateApp() {
    std::string fresh(3000, 'n');
    fresh.replace(0x10, 4, "NRO0");
    const std::string good = makeZip({{"manifest.install", "U: switch/App/App.nro\n"}, {"info.json", "{}"}, {"switch/App/App.nro", fresh}});
    std::vector<ZipFile> files;
    std::string got;
    CHECK(listZip(good, files) && files.size() == 3 && readZip(good, files[2], got) && got == fresh);
    std::string bad = good;
    bad[bad.find("nnnnNRO0") + 50] = 'x';
    CHECK(listZip(bad, files) && !readZip(bad, files[2], got) && got.empty());
    for (size_t n = 0; n < good.size(); ++n)  // cut off anywhere: never read past the end
        if (listZip(std::string_view(good).substr(0, n), files)) CHECK(false);
    std::srand(4);
    for (int i = 0; i < 20000; ++i) {
        std::string s = good;
        for (int k = 0; k < 3; ++k) s[s.size() - 1 - size_t(std::rand()) % 260] = char(std::rand());
        if (listZip(s, files))
            for (const auto& f : files) readZip(s, f, got);
    }

    AppUpdate u {"/switch/moved/App.nro", "App", "2.0", "App", md5Hex(good.data(), good.size()), "/switch/App/App.nro"};
    ZipFile found;
    CHECK(findApp(zipOf(good), u, found) == Package::Ok && found.name == "switch/App/App.nro" && findApp(zipOf("nonsense"), u, found) == Package::Damaged);
    const std::string more = makeZip({{"switch/App/App.nro", fresh}, {"atmosphere/contents/x/exefs.nsp", "x"}});
    AppUpdate um = u;
    um.md5 = md5Hex(more.data(), more.size());
    CHECK(findApp(zipOf(more), um, found) == Package::MoreFiles);

    char dir[] = "/tmp/heliumnx-app-XXXXXX";
    if (!mkdtemp(dir)) { CHECK(false); return; }
    const std::string root = dir;
    fs::setRoot(root);
    std::filesystem::create_directories(root + "/switch/moved");
    std::filesystem::create_directories(root + "/switch/CardsNX");
    auto put = [&](const std::string& path) { std::ofstream(root + path) << "old"; };
    auto read = [&](const std::string& path) {
        std::ifstream in(root + path, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), {});
    };
    put(u.path), put("/switch/CardsNX/CardsNX.nro");
    std::string serve = more;
    http::fakeNet = [&](const std::string& url, bool) {
        http::Response a;
        CHECK(url == "https://switch.cdn.fortheusers.org/zips/App.zip");
        a.status = 200;
        a.body.assign(serve.begin(), serve.end());
        return a;
    };
    {
        Updater up(root, "1.0", {});
        up.load();
        auto wait = [&] { for (bool f = false; up.working(); usleep(1000)) up.poll(f); };
        std::string name;
        up.updateApp(um);
        CHECK(up.updating() == u.path);
        wait();
        CHECK(up.needsStore(u.path) && read(u.path) == "old" && !up.takeUpdated(name) && up.updating().empty());
        up.updateApp(u);  // what comes is another file than the store said
        wait();
        CHECK(up.state() == Updater::State::Failed && read(u.path) == "old");
        CHECK(!fs::exists("/config/HeliumNX/update.zip"));
        const std::string noApp = makeZip({{"switch/App/App.nro", std::string(3000, 'n')}});
        for (const std::string& odd : {bad, noApp}) {  // the store agrees with it, but it is no app that works
            AppUpdate wrong = u;
            wrong.md5 = md5Hex(odd.data(), odd.size()), serve = odd;
            up.updateApp(wrong);
            wait();
            CHECK(up.state() == Updater::State::Failed && read(u.path) == "old" && up.error().starts_with("The download is not") && !fs::exists(u.path + ".new"));
        }
        serve = good;
        up.updateApp(u);
        wait();
        CHECK(!fs::exists("/config/HeliumNX/update.zip"));
        CHECK(up.state() == Updater::State::Idle && read(u.path) == fresh && up.takeUpdated(name) && name == "App is up to date." && !up.takeUpdated(name));
        CHECK(up.info().done.at(u.path) == "2.0" && !fs::exists(u.path + ".old") && !fs::exists(u.path + ".new"));
        // The store says 9.0. What counts is what is in its file.
        const auto app = [](const char* version, char fill) {
            std::string s(0x100 + 0x38 + 0x4000, '\0');
            s.replace(0x10, 4, "NRO0"), s[0x19] = 1;  // the code: 0x100 bytes
            s.replace(0x100, 4, "ASET"), s[0x118] = 0x38, s[0x121] = 0x40;
            s.replace(0x138, 3, "App"), s.replace(0x138 + 0x3060, std::strlen(version), version);
            s[0x80] = fill;
            return s;
        };
        const auto offer = [&](const std::string& nro) {
            serve = makeZip({{"switch/App/App.nro", nro}});
            AppUpdate next = u;
            next.version = "9.0", next.md5 = md5Hex(serve.data(), serve.size());
            up.updateApp(next);
            wait();
        };
        std::ofstream(root + u.path, std::ios::binary) << app("0.6.3", 'a');
        offer(app("0.6.2", 'b'));
        CHECK(up.state() == Updater::State::Failed && up.error().find("older than yours") != std::string::npos && read(u.path) == app("0.6.3", 'a') && !fs::exists(u.path + ".new"));
        CHECK(up.info().done.at(u.path) == "9.0" && !up.takeUpdated(name));
        offer(app("0.6.3", 'c'));  // maybe its maker forgot the number: it does go on the card
        CHECK(up.state() == Updater::State::Idle && read(u.path) == app("0.6.3", 'c') && up.takeUpdated(name) && name == "The HB App Store calls it 9.0, but this App is still 0.6.3.");
        offer(app("9.0", 'd'));
        CHECK(read(u.path) == app("9.0", 'd') && up.takeUpdated(name) && name == "App is up to date.");
        for (const char* path : {"/switch/CardsNX/CardsNX.nro", "/hbmenu.nro", "/switch/gone.nro"}) {
            AppUpdate other = u;
            other.path = path;
            up.updateApp(other);
            CHECK(!up.working() && up.state() == Updater::State::Failed);
        }
        AppUpdate odd = u;
        odd.package = "../App";
        up.updateApp(odd);
        CHECK(!up.working() && read("/switch/CardsNX/CardsNX.nro") == "old");
    }
    UpdateInfo a, b;
    a.launcher = {"9.1", "https://github.com/HolyJoey/HeliumNX/releases/download/v9.1/HeliumNX.nro", std::string(64, 'a'), 5000, "# New\n- \"One\"", "https://github.com/HolyJoey/HeliumNX/releases/download/v9.1/HeliumNX.nro.sig"};
    a.apps = {u}, a.done = {{"/switch/x.nro", "3"}};
    CHECK(parseUpdates(serializeUpdates(a), b) && b.apps.size() == 1 && b.apps[0].md5 == u.md5 && b.apps[0].file == u.file && b.done == a.done);
    CHECK(b.launcher.version == "9.1" && b.launcher.notes == a.launcher.notes && b.launcher.signature == a.launcher.signature);
    http::fakeNet = nullptr;
    std::filesystem::remove_all(root);
}

static void testScreenshots() {
    CHECK(emummcFolder("[emummc]\nenabled=1\r\npath=emuMMC/RAW1\nnintendo_path = emuMMC/RAW1/Nintendo\r\n") == "/emuMMC/RAW1/Nintendo");
    CHECK(emummcFolder("").empty() && emummcFolder("nintendo_path=").empty() && emummcFolder("nintendo_path=../x").empty());
    char dir[] = "/tmp/heliumnx-shots-XXXXXX";
    if (!mkdtemp(dir)) { CHECK(false); return; }
    const std::string root = dir;
    fs::setRoot(root);
    CHECK(findAlbums(root, true).empty());
    auto put = [&](const std::string& path, const std::string& text = "x") {
        std::filesystem::create_directories(std::filesystem::path(root + path).parent_path());
        std::ofstream(root + path) << text;
    };
    put("/Nintendo/Album/2024/01/02/2024010203040500-AA.jpg");
    CHECK(findAlbums(root, true).size() == 1 && findAlbums(root, true)[0].name == "sysMMC");
    put("/emuMMC/emummc.ini", "[emummc]\nnintendo_path=emuMMC/RAW1/Nintendo\n");
    put("/emuMMC/RAW1/Nintendo/Album/2025/01/02/2025010203040500-AA.jpg");
    put("/emuMMC/RAW1/Nintendo/Album/2026/01/02/2026010203040500-AA.jpg");
    put("/emuMMC/RAW1/Nintendo/Album/2026/01/02/2026010203040600-AA.mp4");
    put("/emuMMC/RAW1/Nintendo/Album/2026/01/02/notes.jpg");
    put("/emuMMC/RAW1/Nintendo/Album/Extra/0100/2025/06/02/2025060203040500-AA.JPG");
    auto albums = findAlbums(root, true);
    CHECK(albums.size() == 2 && albums[0].name == "emuMMC" && findAlbums(root, false)[0].name == "sysMMC");
    ShotFinder finder(root, {});
    finder.start(albums[0].path);
    ShotList list;
    for (int i = 0; i < 5000 && !finder.poll(list); ++i) usleep(1000);
    CHECK(list.shots.size() == 3 && list.videos.size() == 1 && list.shots[0].stamp == "20260102030405" && list.shots[1].stamp == "20250602030405");
    finder.start(albums[1].path);
    finder.stop();
    std::filesystem::remove_all(root);
}

// A console that answers late: the one who asks goes on.
void testSideTask() {
    SideTask task;
    CHECK(task.done() && task.wait(0));
    std::atomic<int> ran {0};
    std::atomic<bool> go {false};
    const auto slow = [&] {
        while (!go) usleep(1000);
        ++ran;
    };
    CHECK(task.start(slow) && !task.wait(20) && !task.done() && ran == 0);
    CHECK(!task.start(slow));  // one at a time
    go = true;
    CHECK(task.wait(5000) && task.done() && ran == 1);
    CHECK(task.start(slow) && task.wait(5000) && ran == 2);
    CHECK(task.start(slow));  // its end waits for the answer
}

int main() {
    testSideTask();
    testVersions();
    testSignature();
    testUpdates();
    testPackedZip();
    testUpdateApp();
    testScreenshots();
    testClock();
    testLaunchRules();
    testForwarderPaths();
    testPlayTimes();
    testGreeny();
    testSlots();
    testLooks();
    testBackup();
    testSteamGrid();
    testGridSearch();
    testPixels();
    testArt();
    testPhonePage();
    testPlay();
    testSpace();
    testFixes();
    if (g_failed) return 1;
    std::printf("extras: all checks passed\n");
    return 0;
}
