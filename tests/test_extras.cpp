// Backups, app looks, SteamGridDB answers and the picture slots of the renderer.
#include <sys/stat.h>
#include <unistd.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <vector>

#include <nanovg/image_slots.hpp>

#include "core/backup.hpp"
#include "core/clock.hpp"
#include "core/config.hpp"
#include "core/fs.hpp"
#include "core/looks.hpp"
#include "core/steamgrid.hpp"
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
    s.items["nro:/switch/a.nro"].colour = "#112233";
    s.items["nro:/switch/a.nro"].hidden = true;
    LookStore back;
    CHECK(parseLooks(serializeLooks(s), back) && back.items == s.items && !back.fresh);
    back.items["nro:/switch/c.nro"].opened = true;
    CHECK(!back.isNew("nro:/switch/c.nro", 5001));
    CHECK(parseLooks(R"({"apps":{"k":{"picture":"../../x.png","colour":"red"}}})", back));
    CHECK(back.get("k").picture.empty() && back.get("k").colour.empty());
    CHECK(!parseLooks("{", back));
}

static void testBackup() {
    namespace sfs = std::filesystem;
    const sfs::path root = sfs::temp_directory_path() / "ltnx_test_backup";
    sfs::remove_all(root);
    sfs::create_directories(root);
    fs::setRoot(root.string());
    const std::string c = "/config/TilesNX/";
    CHECK(makeBackup(1000000000).empty());  // nothing to back up
    fs::makeDirs("/config/TilesNX");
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
    {   // found in SwitchU's settings once, then kept in our own file
        char tmpl[] = "/tmp/ltnx-key-XXXXXX";
        const char* dir = mkdtemp(tmpl);
        CHECK(dir != nullptr);
        const std::string root = dir ? dir : "";
        fs::setRoot(root);
        CHECK(loadSteamGridKey(root).empty() && !fs::exists("/config/TilesNX/steamgriddb.txt"));
        CHECK(std::system(("mkdir -p " + root + "/config/SwitchU && echo '{\"steamGridDbApiKey\": \"" + key + "\"}' > " + root + "/config/SwitchU/settings.json").c_str()) == 0);
        CHECK(loadSteamGridKey(root) == key);
        CHECK(std::system(("rm -r " + root + "/config/SwitchU").c_str()) == 0);
        CHECK(loadSteamGridKey(root) == key);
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
    const std::string root = "/tmp/tilesnx-test-grid-" + std::to_string(getpid());
    CHECK(std::system(("mkdir -p " + root + "/config/TilesNX && echo 0123456789abcdef0123456789abcdef > " + root + "/config/TilesNX/steamgriddb.txt").c_str()) == 0);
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
        SteamGrid grid(root, {});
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
        grid.search("Something Else");
        wait([&] { return grid.state() != SteamGrid::State::Working; });
        CHECK(grid.state() == SteamGrid::State::NotFound && grid.pictures().empty());
    }
    CHECK(failures == 0);
    http::fakeNet = nullptr;
    CHECK(std::system(("rm -r " + root).c_str()) == 0);
}

static void testFixes() {
    // Pins after a rename go where their kind is, never to System.
    StartLayout l;
    l.groups = {{"My games", {{"game:01"}}}, {"Tools", {{"nro:/a"}, {"nro:/b"}}}, {"System", {{"builtin:settings"}}}};
    AppEntry game, app;
    game.kind = AppEntry::Kind::Game, game.appId = 0x0100000000010000;
    app.nroPath = "/switch/c.nro";
    pin(l, game);
    pin(l, app);
    CHECK(l.groups.size() == 3 && l.groups[0].tiles.size() == 2 && l.groups[1].tiles.size() == 3);
    l.groups = {{"System", {{"builtin:settings"}}}};
    pin(l, app);
    CHECK(l.groups.size() == 2 && l.groups[0].name == "Homebrew");
    // Saved options: default cores stay default, 4 stays 4.
    OptionsStore o;
    CHECK(parseOptions(R"({"apps":{"a":{"cores":4},"b":{"args":"x"}}})", o) && o.get("a").cores == 4 && o.get("b").cores == 0);
    HistoryStore h, h2;
    h.hosted[0x0100D2F00D5C0000] = 90;
    CHECK(parseHistory(serializeHistory(h), h2) && h2.hosted == h.hosted);
    HostShape s {1, 3, 36, true, 2, 4, 39}, s2;
    CHECK(parseHostShape(serializeHostShape(s), s2) && s2.launchedIn == 2 && s2.launchedCores == 4 && s2.launchedAddressSpace == 39);
    AppSettings a, b;
    a.darkMode = a.clock12 = a.monthFirst = a.fahrenheit = a.showHidden = a.clockSeconds = true, a.hostGame = 0x0100D2F00D5C0000;
    CHECK(parseAppSettings(serializeAppSettings(a), b) && b.darkMode && b.clock12 && b.monthFirst && b.fahrenheit && b.showHidden && b.clockSeconds && b.hostGame == a.hostGame);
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
    // Default options never ask for another process, whatever the app TilesNX runs in has.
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

int main() {
    testClock();
    testLaunchRules();
    testForwarderPaths();
    testSlots();
    testLooks();
    testBackup();
    testSteamGrid();
    testGridSearch();
    testFixes();
    if (g_failed) return 1;
    std::printf("extras: all checks passed\n");
    return 0;
}
