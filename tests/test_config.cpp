// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// start.json: round trip, old key forms, broken input, default layout.
#include <cstdio>
#include <string>

#include "core/config.hpp"
#include "core/sounds.hpp"
#include "platform/platform.hpp"
#include "core/sysmodules.hpp"
#include "ui/idle.hpp"

#include <filesystem>
#include <fstream>

using namespace ltnx;
static int g_failed = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "%s:%d: FAIL: %s\n", __FILE__, __LINE__, #cond); \
            ++g_failed;                                                          \
        }                                                                        \
    } while (0)

static void testIdle() {
    Idle idle;
    Input none, a, touch, lift, back;
    a.down = BtnA;
    touch.touching = touch.touchBegan = true;
    lift.touchEnded = true;
    back.redraw = true;
    uint64_t t = 1000000;
    const auto wait = [&](int seconds) {  // the main loop
        for (int i = 0; i < seconds; ++i, t += 1000) {
            CHECK(!idle.use(none, t));
            idle.update(t, true);
        }
        return idle.time(t);
    };
    CHECK(wait(100) == 100000);
    CHECK(!idle.use(a, t) && idle.time(t) == 0);  // the screen was bright: a press does what it always does
    CHECK(wait(130) == 130000 && idle.stageTime(t) == 130000);
    idle.dim(t);
    idle.nextStage(t);  // the lock screen: still dim
    CHECK(idle.dimmed() && idle.stageTime(t) == 0 && idle.time(t) == 130000);
    CHECK(idle.dimmed() && idle.fading(t) && idle.black(t) == 0);
    idle.dim(t + 2000);  // again: goes on
    CHECK(!idle.fading(t + 2000) && idle.black(t + 2000) == Idle::kDim);
    CHECK(idle.use(a, t) && !idle.dimmed() && !idle.use(a, t));  // the first press only makes it bright
    idle.dim(t);  // so does a finger, until it is lifted
    CHECK(idle.use(touch, t) && idle.use(touch, t) && idle.use(lift, t) && !idle.use(touch, t) && !idle.use(lift, t));
    idle.dim(t);
    CHECK(!idle.use(back, t) && !idle.dimmed());
    wait(100);
    idle.dim(t);
    CHECK(idle.update(t, false) && !idle.dimmed() && idle.time(t) == 0 && !idle.update(t, false));  // not on this page
    wait(100);
    t += 3600000;  // a game was played
    idle.update(t, true);
    CHECK(idle.time(t) == 0);

    AppSettings s, got;
    CHECK(s.dimAfter == 1 && s.lockAfter == 2 && s.sleepAfter == 5);
    CHECK(s.wifiRests);
    s.dimAfter = 5, s.lockAfter = 10, s.sleepAfter = 0, s.wifiRests = false;
    CHECK(parseAppSettings(serializeAppSettings(s), got) && got.dimAfter == 5 && got.lockAfter == 10 && got.sleepAfter == 0 && !got.wifiRests);
    AppSettings odd;
    parseAppSettings(R"({"version":1,"lockAfter":3,"sleepAfter":"x"})", odd);
    CHECK(odd.lockAfter == 2 && odd.sleepAfter == 5);
}

static void testStartModes() {
    AppEntry app;  // a homebrew with two forwarders
    app.name = "Bear", app.nroPath = "/switch/bear.nro", app.appId = 0x0500000000000001ULL;
    app.forwarders = {{app.appId, "Bear"}, {0x0500000000000002ULL, "Bear 2"}};
    AppEntry game;
    game.kind = AppEntry::Kind::Game, game.appId = 0x0100000000010000ULL;

    LaunchOptions o;
    CHECK(startModeOf(o, app) == StartMode::Normal);
    o = withStartMode(o, StartMode::FullPower, app);
    CHECK(o.cores == 4 && o.addressSpace == 39 && startModeOf(o, app) == StartMode::FullPower);
    o.args = "-x";
    CHECK(startModeOf(o, app) == StartMode::Custom);
    o = withStartMode(o, StartMode::Forwarder, app);
    CHECK(o.viaForwarder && !o.changesStart() && startModeOf(o, app) == StartMode::Forwarder);
    CHECK(withStartMode(o, StartMode::Normal, app).isDefault());
    AppEntry without = app;  // its forwarders were deleted: Start still works
    without.appId = 0, without.forwarders.clear();
    CHECK(startModeOf(o, without) == StartMode::Normal);
    o = withStartMode({}, StartMode::FullPower, game);
    CHECK(o.cores == 4 && o.addressSpace == 0 && startModeOf(o, game) == StartMode::FullPower);
    LaunchOptions kept;
    kept.nro = "/switch/x.nro";  // what the user picked for a forwarder stays
    CHECK(withStartMode(kept, StartMode::Normal, app).nro == kept.nro);

    StartLayout l;
    l.groups.push_back({"Games", {{gameKey(1)}, {gameKey(0x0500000000000002ULL)}, {gameKey(0x0500000000000001ULL)}}});
    l.groups.push_back({"Other", {{gameKey(0x0500000000000001ULL)}, {nroKey(app.nroPath)}}});
    l.removed = {gameKey(0x0500000000000001ULL), gameKey(7)};
    CHECK(tidyTiles(l, {app, game}) && !tidyTiles(l, {app, game}));
    CHECK(l.groups[0].tiles.size() == 2 && l.groups[0].tiles[1].key == nroKey(app.nroPath) && l.groups[1].tiles.size() == 1);
    CHECK(l.removed.size() == 1 && isPinned(l, without));
    StartLayout gone;
    gone.removed = {gameKey(0x0500000000000002ULL)};
    CHECK(tidyTiles(gone, {app}) && gone.removed[0] == nroKey(app.nroPath) && pinMissing(gone, {without}, [](const AppEntry&) { return false; }) == 0);
}

int main() {
    testStartModes();
    testIdle();
    // The plan's example form ("nro", "builtin") and the saved form ("key").
    const char* json = R"({
      "version": 1, "ground": "#03343b",
      "groups": [
        { "name": "Games", "tiles": [
          { "nro": "/switch/buckshot_roulette/Buckshot.nro", "size": "large" },
          { "game": "0100000000010000", "size": "medium" },
          { "builtin": "sdcard", "size": "wide" },
          { "key": "nro:/switch/x.nro", "size": "nonsense" },
          { "size": "small" }
        ] },
        { "name": "Empty", "tiles": [] }
      ]
    })";
    StartLayout l;
    CHECK(parseStartLayout(json, l));
    CHECK(l.groups.size() == 1);           // the empty one is dropped
    CHECK(l.groups[0].tiles.size() == 3);  // so are the tile without a key and the built-in one of very old layouts
    CHECK(l.groups[0].tiles[0].key == "nro:/switch/buckshot_roulette/buckshot.nro");
    CHECK(l.groups[0].tiles[1].key == "game:0100000000010000");
    CHECK(l.groups[0].tiles[2].key == "nro:/switch/x.nro");

    StartLayout again;
    CHECK(parseStartLayout(serializeStartLayout(l), again));
    CHECK(serializeStartLayout(again) == serializeStartLayout(l));

    StartLayout keep = l;
    CHECK(!parseStartLayout("{ broken", keep));
    CHECK(!parseStartLayout("[1,2]", keep));
    CHECK(keep.groups.size() == 1);  // untouched on failure

    // Default: ports (homebrew with a forwarder) first, then games by recency.
    std::vector<AppEntry> cat(4);
    cat[0].kind = AppEntry::Kind::Homebrew;
    cat[0].nroPath = "/switch/bo3/bo3.nro";
    cat[0].appId = 0x0500000000000001;
    cat[1].kind = AppEntry::Kind::Game;
    cat[1].appId = 0x0100000000020000;
    cat[1].rank = 1;
    cat[2].kind = AppEntry::Kind::Game;
    cat[2].appId = 0x0100000000010000;
    cat[2].rank = 0;
    cat[3].kind = AppEntry::Kind::Homebrew;
    cat[3].nroPath = "/switch/NX-Shell/NX-Shell.nro";
    StartLayout d = defaultStartLayout(cat);
    CHECK(d.groups.size() == 2);
    CHECK(d.groups[0].tiles.size() == 3);
    CHECK(d.groups[0].tiles[0].key == "nro:/switch/bo3/bo3.nro");
    CHECK(d.groups[0].tiles[1].key == "game:0100000000010000");  // most recent game next
    CHECK(d.groups[1].tiles[0].key == "nro:/switch/nx-shell/nx-shell.nro");
    CHECK(defaultStartLayout({}).groups.empty());

    // Pin and unpin, including a tile pinned by the forwarder's game key.
    StartLayout pl = d;
    AppEntry game;
    game.kind = AppEntry::Kind::Game;
    game.appId = 0x0100000000030000;
    CHECK(!isPinned(pl, game));
    pin(pl, game);
    CHECK(isPinned(pl, game));
    CHECK(pl.groups[0].tiles.back().key == "game:0100000000030000");  // into "Games"
    pin(pl, game);
    CHECK(pl.groups[0].tiles.size() == 4);  // no duplicate
    pl.groups[1].tiles.push_back({"game:0500000000000001"});  // bo3 by forwarder ID
    unpin(pl, cat[0]);
    CHECK(!isPinned(pl, cat[0]));
    unpin(pl, cat[3]);
    CHECK(pl.groups.size() == 1);  // "Homebrew" emptied and removed
    StartLayout none;
    pin(none, cat[3]);
    CHECK(none.groups.size() == 1 && none.groups[0].name == "Homebrew");

    // Everything installed goes on the home screen, what was taken off stays off.
    {
        const auto all = [](const AppEntry&) { return false; };
        StartLayout am;
        am.groups = {{"Mine", {{entryKey(cat[1])}}}, {"Homebrew", {{"nro:/switch/gone.nro"}}}};
        CHECK(pinMissing(am, cat, [&](const AppEntry& e) { return entryKey(e) == entryKey(cat[2]); }) == 2 && !isPinned(am, cat[2]));
        CHECK(findGroup(am, "Mine") == 0 && am.groups[0].tiles[0].key == entryKey(cat[1]) && inGroup(am, 1, cat[3]) && am.groups[1].tiles.size() == 2);
        CHECK(pinMissing(am, cat, all) == 1 && pinMissing(am, cat, all) == 0);
        unpin(am, cat[3]);
        StartLayout kept;
        CHECK(parseStartLayout(serializeStartLayout(am), kept) && kept.removed == am.removed && pinMissing(kept, cat, all) == 0 && !isPinned(kept, cat[3]));
        pin(kept, cat[3]);
        CHECK(isPinned(kept, cat[3]) && kept.removed.empty());
        const int g = findGroup(kept, "Homebrew");
        removeTile(kept, {g, int(kept.groups[size_t(g)].tiles.size()) - 1}), removeTile(kept, {9, 0}), removeTile(kept, {0, 9});
        CHECK(!isPinned(kept, cat[3]) && pinMissing(kept, cat, all) == 0);
        moveToGroup(kept, cat[3], -1, "New");
        CHECK(kept.removed.empty() && inGroup(kept, findGroup(kept, "New"), cat[3]));
        removeGroup(kept, findGroup(kept, "New"));
        CHECK(pinMissing(kept, cat, all) == 0 && !isPinned(kept, cat[3]));
        // Taken off by its forwarder, before the homebrew behind it was known.
        StartLayout fw;
        fw.removed = {"game:0500000000000001"};
        CHECK(pinMissing(fw, cat, all) == 3 && !isPinned(fw, cat[0]));
        // No maximum.
        std::vector<AppEntry> many(120);
        for (size_t i = 0; i < many.size(); ++i) many[i].nroPath = "/switch/" + std::to_string(i) + ".nro";
        CHECK(defaultStartLayout(many).groups[0].tiles.size() == 120);
    }

    // Move between groups, a new group, remove a group.
    StartLayout mv = d;
    CHECK(findGroup(mv, "Homebrew") == 1 && findGroup(mv, "Ports") == -1);
    moveToGroup(mv, cat[0], 1);
    CHECK(mv.groups[0].tiles.size() == 2 && mv.groups[1].tiles.size() == 2 && mv.groups[1].tiles.back().key == entryKey(cat[0]));
    moveToGroup(mv, cat[3], 1);
    CHECK(mv.groups[1].tiles.size() == 2 && mv.groups[1].tiles[0].key == entryKey(cat[3]));  // there already
    moveToGroup(mv, cat[0], -1, "Ports");
    CHECK(mv.groups.size() == 3 && mv.groups[2].name == "Ports" && mv.groups[2].tiles.size() == 1 && mv.groups[1].tiles.size() == 1);
    moveToGroup(mv, cat[3], 2);  // "Homebrew" is empty now and goes
    CHECK(mv.groups.size() == 2 && mv.groups[1].name == "Ports" && mv.groups[1].tiles.size() == 2);
    mv.groups[0].tiles.push_back({"game:0500000000000001"});  // bo3 also by its forwarder: taken out as well
    moveToGroup(mv, cat[0], 1);
    CHECK(mv.groups[0].tiles.size() == 2 && mv.groups[1].tiles.size() == 2);
    CHECK(inGroup(mv, 1, cat[0]) && !inGroup(mv, 0, cat[0]) && !inGroup(mv, 5, cat[0]) && !inGroup(mv, -1, cat[0]));
    removeGroup(mv, 1), removeGroup(mv, 7), removeGroup(mv, -1);
    CHECK(mv.groups.size() == 1 && !isPinned(mv, cat[0]));

    // options.json round trip; default options are not stored.
    OptionsStore os;
    LaunchOptions o;
    o.args = "--lock30=1 \"a b\"";
    o.viaForwarder = true;
    os.set("nro:/switch/bo3/bo3.nro", o);
    {
        LaunchOptions picked;
        picked.nro = "/switch/y.nro";
        OptionsStore one, again;
        one.set("game:0500000000000001", picked);
        CHECK(!picked.isDefault() && !picked.changesStart() && parseOptions(serializeOptions(one), again) && again.get("game:0500000000000001").nro == "/switch/y.nro");
    }
    os.set("nro:/switch/x.nro", LaunchOptions {});
    CHECK(os.items.size() == 1);
    OptionsStore os2;
    CHECK(parseOptions(serializeOptions(os), os2));
    CHECK(os2.items.size() == 1);
    CHECK(os2.get("nro:/switch/bo3/bo3.nro").args == o.args);
    CHECK(os2.get("nro:/switch/bo3/bo3.nro").viaForwarder);
    CHECK(os2.get("nro:/switch/none.nro").isDefault());
    LaunchOptions cleared;
    os2.set("nro:/switch/bo3/bo3.nro", cleared);
    CHECK(os2.items.empty());
    CHECK(!parseOptions("{\"apps\": 3}", os2));

    // Settings: round trip, defaults, broken input.
    AppSettings st;
    CHECK(st.motion && st.art && st.style == kCinema && st.backdrop == kBackAuto);
    st.motion = false;
    AppSettings st2;
    CHECK(parseAppSettings(serializeAppSettings(st), st2));
    CHECK(!st2.motion);
    // Lock screen: off by default, round trip, and picture names that are paths are refused.
    CHECK(st2.lockScreen);  // on unless turned off
    st.lockScreen = false;
    CHECK(parseAppSettings(serializeAppSettings(st), st2) && !st2.lockScreen);
    AppSettings old;  // up to 0.9.3: off without anyone having chosen it
    CHECK(parseAppSettings(R"({"version":1,"lockScreen":false})", old) && old.lockScreen);
    st.lockScreen = true, st.unlockedBoot = 1766500000, st.picture = "fjord.jpg", st.backdrop = kBackPicture;
    AppSettings st4;
    CHECK(parseAppSettings(serializeAppSettings(st), st4));
    CHECK(st4.lockScreen && st4.unlockedBoot == 1766500000);
    st.unlockedAfter = 65;
    CHECK(parseAppSettings(serializeAppSettings(st), st4) && st4.unlockedAfter == 65);
    CHECK(!isNewBoot(st4.unlockedBoot, st4.unlockedAfter, 1766500000, 65) && !isNewBoot(st4.unlockedBoot, st4.unlockedAfter, 1766500003, 4000));  // back from an app
    CHECK(isNewBoot(st4.unlockedBoot, st4.unlockedAfter, 1766500118, 17) && isNewBoot(st4.unlockedBoot, st4.unlockedAfter, 1766500030, 17));      // restarted at once
    CHECK(isNewBoot(st4.unlockedBoot, st4.unlockedAfter, 1766586400, 90) && isNewBoot(0, 0, 1766500000, 17));
    st.usbPc = true, st.usbBoot = 1766500000, st.usbAfter = 90;
    AppSettings usb;
    CHECK(parseAppSettings(serializeAppSettings(st), usb) && usb.usbPc && usb.usbBoot == 1766500000 && usb.usbAfter == 90);
    st.usbPc = false;
    CHECK(st4.picture == "fjord.jpg" && st4.backdrop == kBackPicture);
    AppSettings st5;
    CHECK(parseAppSettings(R"({"picture":"../x.png","background":"red"})", st5));
    CHECK(st5.picture.empty() && st5.background == "#0c0e13");
    // A built-in wallpaper from before they were gone: the artwork instead.
    CHECK(parseAppSettings(R"({"picture":"photo:fjord.jpg","backdrop":4})", st5) && st5.picture.empty() && st5.backdrop == kBackAuto);
    CHECK(AppSettings().lockBack == kLockSame && AppSettings().lockBlur && st5.lockBack == kLockSame);
    AppSettings blur;  // the switch in quick settings says what the home screen shows
    CHECK(!homeBlurred(blur));
    blur.style = kArcade;
    CHECK(homeBlurred(blur));
    blur.backdrop = kBackSharp;
    CHECK(!homeBlurred(blur));
    blur.backdrop = kBackPicture;
    CHECK(!homeBlurred(blur));
    blur.pictureBlur = true;
    CHECK(homeBlurred(blur));
    blur.backdrop = kBackPlain;
    CHECK(!homeBlurred(blur));
    st.lockBack = kLockPicture, st.lockBlur = false, st.lockPicture = "sea.png";
    CHECK(parseAppSettings(serializeAppSettings(st), st5) && st5.lockBack == kLockPicture && !st5.lockBlur && st5.lockPicture == "sea.png" && st5.picture == st.picture);
    CHECK(parseAppSettings(R"({"lockBack":3,"lockPicture":"../x.png"})", st5) && st5.lockBack == kLockPicture && st5.lockPicture == "sea.png");
    st.style = kStage, st.backdrop = kBackStrong, st.dim = 2, st.art = false;
    CHECK(parseAppSettings(serializeAppSettings(st), st5) && st5.style == kStage && st5.backdrop == kBackStrong && st5.dim == 2 && !st5.art);
    CHECK(parseAppSettings(R"({"style":9,"backdrop":-1,"dim":7})", st5) && st5.style < 4 && st5.style >= 0 && st5.backdrop >= 0 && st5.backdrop < 6 && st5.dim < 3);
    CHECK(homeStyles().size() == 4 && backdrops().size() == 6 && dims().size() == 3);
    AppSettings st3;
    CHECK(!parseAppSettings("nope", st3));
    CHECK(st3.motion);

    // Address space and cores in options.json.
    {
        OptionsStore os;
        LaunchOptions o;
        o.cores = 4;
        o.addressSpace = 36;
        CHECK(o.special() && !o.isDefault());
        os.set("nro:/switch/a.nro", o);
        OptionsStore back;
        CHECK(parseOptions(serializeOptions(os), back));
        CHECK(back.get("nro:/switch/a.nro").cores == 4 && back.get("nro:/switch/a.nro").addressSpace == 36);
        CHECK(!LaunchOptions {}.special());
    }

    // Host settings and history round trip; relative times.
    {
        HostShape h {0x0100000000010000ULL, 3, 36, true};
        HostShape back;
        CHECK(parseHostShape(serializeHostShape(h), back));
        CHECK(back.programId == h.programId && back.cores == 3 && back.addressSpace == 36 && back.relaunched);
        HistoryStore hs;
        hs.record("nro:/switch/a.nro", 1000);
        hs.record("nro:/switch/a.nro", 5000);
        HistoryStore hb;
        CHECK(parseHistory(serializeHistory(hs), hb));
        CHECK(hb.items["nro:/switch/a.nro"].count == 2 && hb.items["nro:/switch/a.nro"].last == 5000);
        CHECK(relativeTime(1000, 1030) == "just now");
        CHECK(relativeTime(1000, 1000 + 300) == "5 min ago");
        CHECK(relativeTime(1000, 1000 + 3 * 3600) == "3 h ago");
        CHECK(relativeTime(1000, 1000 + 30 * 3600) == "yesterday");
        CHECK(relativeTime(1000, 1000 + 4 * 86400) == "4 days ago");
    }

    // Sysmodules: only folders with exefs.nsp plus flags or toolbox.json.
    {
        namespace sfs = std::filesystem;
        const sfs::path root = sfs::temp_directory_path() / "ltnx_test_sysmodules";
        sfs::remove_all(root);
        const sfs::path c = root / "atmosphere" / "contents";
        auto touch = [](const sfs::path& f, const char* text) { std::ofstream(f) << text; };
        sfs::create_directories(c / "420000000007E51A" / "flags");
        touch(c / "420000000007E51A" / "exefs.nsp", "");
        touch(c / "420000000007E51A" / "flags" / "boot2.flag", "");
        touch(c / "420000000007E51A" / "toolbox.json", "{\"name\":\"nx-ovlloader\"}");
        sfs::create_directories(c / "00FF0000636C6BFF" / "flags");
        touch(c / "00FF0000636C6BFF" / "exefs.nsp", "");
        sfs::create_directories(c / "0100000000001234");  // a game mod: exefs.nsp only
        touch(c / "0100000000001234" / "exefs.nsp", "");
        sfs::create_directories(c / "not-an-id" / "flags");
        touch(c / "not-an-id" / "exefs.nsp", "");
        const auto mods = scanSysmodules(root.string());
        CHECK(mods.size() == 2);
        if (mods.size() == 2) {
            CHECK(mods[0].idText == "00FF0000636C6BFF" && mods[0].name == "00FF0000636C6BFF" && !mods[0].bootFlag);
            CHECK(mods[1].name == "nx-ovlloader" && mods[1].bootFlag && mods[1].hasToolbox);
            CHECK(mods[1].id == 0x420000000007E51AULL);
        }
        CHECK(scanSysmodules((root / "missing").string()).empty());
        // The same for the log.
        const auto lines = sysmoduleLines(mods, [](uint64_t id) { return id == 0x420000000007E51AULL ? 1 : 0; });
        CHECK(lines.size() == 1 && lines[0] == "sysmodules: 00FF0000636C6BFF (not at boot, not running), nx-ovlloader 420000000007E51A (at boot, running)");
        const auto unknown = [](uint64_t) { return -1; };
        CHECK(sysmoduleLines({}, unknown) == std::vector<std::string> {"sysmodules: none"});
        Sysmodule loud;
        loud.idText = "0100000000000001", loud.name = "a\nb" + std::string(300, 'x');
        const auto many = sysmoduleLines(std::vector<Sysmodule>(30, loud), unknown);
        CHECK(many.size() > 1);
        for (const std::string& l : many) CHECK(l.size() < 480 && l.starts_with("sysmodules: a b") && l.find('\n') == std::string::npos);
        sfs::create_directories(c / "0100000000001234" / "cheats");
        CHECK(gameMods(root.string(), 0x0100000000001234ULL) == "exefs.nsp, cheats" && gameMods(root.string(), 1).empty());
        // Switch Frame Tap: there, and on.
        CHECK(!frameTapEnabled(root.string()));
        const sfs::path tap = c / "0100000000000C21";
        sfs::create_directories(tap / "flags");
        touch(tap / "exefs.nsp", "");
        CHECK(!frameTapEnabled(root.string()));
        touch(tap / "flags" / "boot2.flag", "");
        CHECK(frameTapEnabled(root.string()));
        sfs::remove(tap / "exefs.nsp");
        CHECK(!frameTapEnabled(root.string()));
        // Read as plain text before the launcher has a screen (NxPlatform::openScreen).
        AppSettings tapOff;
        CHECK(tapOff.frameTap);
        CHECK(!tapOff.checkClock && serializeAppSettings(tapOff).find("checkClock") == std::string::npos);
        tapOff.checkClock = true;
        CHECK(serializeAppSettings(tapOff).find("\"checkClock\": true") != std::string::npos);
        tapOff.frameTap = false;
        CHECK(serializeAppSettings(tapOff).find("\"frameTap\": false") != std::string::npos);
        sfs::remove_all(root);
    }

    // Homebrew play time from the system's focus log.
    {
        using E = FocusEvent;
        using T = FocusEvent::Type;
        CHECK(sessionOf({}, 1000, 1600).seconds == 600);  // never left the screen
        CHECK(sessionOf({E {T::Launch, 500}, E {T::Exit, 1300}}, 1000, 9000).seconds == 300);
        CHECK(sessionOf({E {T::OutOfFocus, 1100}, E {T::InFocus, 5000}, E {T::Exit, 5200}}, 1000, 9000).seconds == 300);
        // A 4-core launch restarts the app at once; a start an hour later is another session.
        CHECK(sessionOf({E {T::Exit, 1002}, E {T::Launch, 1005}, E {T::Exit, 1605}, E {T::Launch, 5000}}, 1000, 9000).seconds == 602);
        CHECK(sessionOf({E {T::OutOfFocus, 1100}, E {T::Exit, 1101}}, 1000, 9000).seconds == 100);
        // The console slept while it was open: that is not playing (Black Ops II got 4 minutes, Naughty Bear a whole night).
        CHECK(sessionOf({E {T::Launch, 1001}, E {T::Sleep, 1100}, E {T::Wake, 8000}, E {T::Exit, 8050}}, 1000, 9000).seconds == 150);
        CHECK(sessionOf({E {T::Sleep, 1100}, E {T::OutOfFocus, 1101}, E {T::InFocus, 7999}, E {T::Wake, 8000}, E {T::Exit, 8050}}, 1000, 9000).seconds == 150);
        CHECK(sessionOf({E {T::Sleep, 1100}, E {T::Wake, 2000}, E {T::Sleep, 2001}, E {T::Wake, 8000}}, 1000, 8100).seconds == 201);
        CHECK(sessionOf({E {T::OutOfFocus, 1100}, E {T::Sleep, 1200}, E {T::Wake, 8000}, E {T::InFocus, 8100}, E {T::Exit, 8150}}, 1000, 9000).seconds == 150);
        CHECK(sessionOf({E {T::Sleep, 1100}}, 1000, 9000).seconds == 100);
        CHECK(sessionOf({}, 1000, 1600).end == 1600 && sessionOf({E {T::Exit, 1300}, E {T::Launch, 5000}}, 1000, 9000).end == 1300);
        HistoryStore h, h2;
        h.record("nro:/a", 5);
        h.items["nro:/a"].seconds = 7200, h.pendingKey = "nro:/a", h.pendingSince = 99, h.pendingProgram = 0x05FF887D7F760000ULL;
        h.items["nro:/a"].users["u1"] = {3600, 77}, h.pendingUser = "u1";
        CHECK(parseHistory(serializeHistory(h), h2));
        CHECK(h2.items["nro:/a"].seconds == 7200 && h2.pendingKey == "nro:/a" && h2.pendingSince == 99 &&
              h2.pendingProgram == h.pendingProgram);
        CHECK(h2.pendingUser == "u1" && h2.items["nro:/a"].users["u1"].seconds == 3600 && h2.items["nro:/a"].users["u1"].last == 77);
        {
            HistoryStore old;
            old.items["nro:/a"].count = 3, old.items["nro:/a"].last = 50, old.items["nro:/a"].seconds = 60000, old.items["nro:/a"].users["u1"] = {90, 50};
            old.items["nro:/b"].seconds = 600;
            old.hosted[8] = 60600, old.hosted[9] = 120, old.forwarders[0x05A0] = "nro:/a", old.forwarders[0x05B0] = "nro:/b";
            resetPlayTime(old, "nro:/a", [](uint64_t id) { return id == 8 ? 100 : id == 0x05A0 ? 40 : id == 0x05B0 ? 7 : 0; });
            CHECK(old.items["nro:/a"].seconds == 0 && old.items["nro:/a"].users.empty() && old.items["nro:/a"].count == 3 && old.items["nro:/a"].last == 50);
            CHECK(old.items["nro:/b"].seconds == 600 && old.hosted[9] == 120 && !old.hosted.count(0x05B0));
            CHECK(ownMinutes(old, 0x05A0, 40) == 0 && ownMinutes(old, 0x05A0, 45) == 5);  // what its forwarder gets from now on counts
            CHECK(ownMinutes(old, 8, 100) == 0 && ownMinutes(old, 8, 130) == 30);         // and so does the game it ran in
        }
        // A game that is open: only who plays is noted, its own times stay the system's.
        CHECK(!h2.pendingOwn && ownLast(h2, h2.pendingProgram, 500) == 500);
        h.pendingOwn = true, h.pendingKey = "game:1";
        HistoryStore h3;
        CHECK(parseHistory(serializeHistory(h), h3) && h3.pendingOwn && h3.pendingKey == "game:1" && h3.pendingUser == "u1");
        CHECK(serializeHistory(h).find("\"running\"") == std::string::npos);  // an older HeliumNX leaves it alone
    }

    // Moving tiles in edit mode.
    {
        StartLayout l;
        l.groups = {{"G", {{"a"}, {"b"}, {"c"}}}, {"H", {{"d"}}}};
        auto text = [&] {
            std::string s;
            for (const auto& g : l.groups) {
                s += g.name + ":";
                for (const auto& t : g.tiles) s += t.key;
                s += " ";
            }
            return s;
        };
        TilePos p = moveTile(l, {0, 0}, {0, 2});  // forward, to the place of c
        CHECK(text() == "G:bca H:d " && p.group == 0 && p.index == 2);
        p = moveTile(l, {0, 2}, {0, 0});  // and back
        CHECK(text() == "G:abc H:d " && p.index == 0);
        p = moveTile(l, {0, 1}, {1, 0});  // before d
        CHECK(text() == "G:ac H:bd " && p.group == 1 && p.index == 0);
        p = moveTile(l, {1, 1}, {2, 0});  // a new group
        CHECK(text() == "G:ac H:b :d " && p.group == 2);
        p = moveTile(l, {2, 0}, {3, 0});  // alone in the last group already
        CHECK(text() == "G:ac H:b :d " && p.group == 2);
        p = moveTile(l, {1, 0}, {2, 1});  // H is left empty and goes; the target shifts
        CHECK(text() == "G:ac :db " && p.group == 1 && p.index == 1);
        p = moveTile(l, {0, 0}, {0, 2});  // the end of its own group
        CHECK(text() == "G:ca :db " && p.index == 1);
        p = moveTile(l, {7, 0}, {0, 0});  // nonsense is refused
        CHECK(text() == "G:ca :db " && p.group == 7);
        l.groups = {{"G", {{"a"}}}, {"H", {{"d"}}}};
        p = moveTile(l, {0, 0}, {2, 0});  // the only tile of G: its name goes along
        CHECK(text() == "H:d G:a " && p.group == 1);

        const TileGroup g {"G", {{"a"}, {"b"}, {"c"}, {"d"}}};
        const std::map<std::string, TileUsage> use {{"b", {600, 0, 100}}, {"c", {0, 9, 300}}, {"d", {0, 2, 200}}};
        CHECK((orderTiles(g, 0, use) == std::vector<int> {0, 1, 2, 3}));
        CHECK((orderTiles(g, 1, use) == std::vector<int> {2, 3, 1, 0}));
        CHECK((orderTiles(g, 2, use) == std::vector<int> {1, 2, 3, 0}));
        CHECK((orderTiles(g, 2, {}) == std::vector<int> {0, 1, 2, 3}));
        CHECK((orderTiles(g, 3, use, {{"a", "zelda"}, {"b", "Limbo"}, {"c", "Akira"}, {"d", "limbo 2"}}) == std::vector<int> {2, 1, 3, 0}));
        CHECK((orderTiles(g, 3, use) == std::vector<int> {0, 1, 2, 3}));
        AppSettings a, b;
        a.tileOrder = 2;
        a.startTab = "My \"games\"";
        CHECK(parseAppSettings(serializeAppSettings(a), b) && b.startTab == a.startTab);
        AppSettings none, recent, own;  // up to 0.9.5.2 "" was saved when nothing was chosen
        CHECK(parseAppSettings(R"({"startTab": ""})", none) && none.startTab == "Games" && parseAppSettings(R"({"startTab": 5})", none) && none.startTab == "Games");
        CHECK(parseAppSettings(R"({"startTab": "Recent", "recent": true})", recent) && recent.startTab == "Games");  // that tab is gone
        CHECK(parseAppSettings(R"({"startTab": "Recent"})", own) && own.startTab == "Recent");  // a group somebody made
        CHECK(parseAppSettings(serializeAppSettings(a), b) && b.tileOrder == 2);
        AppSettings c;
        CHECK(parseAppSettings(R"({"tileOrder":7})", c) && c.tileOrder == 0);
    }

    if (g_failed) {
        std::fprintf(stderr, "%d check(s) failed\n", g_failed);
        return 1;
    }
    {  // sound effects: which one, where it is in the file, and the settings
        using S = Sound;
        const auto of = [](SoundMoment m) { return soundOf(m); };
        CHECK(of({.down = BtnRight, .reacted = true}) == S::Move);
        CHECK(of({.down = BtnRight}) == S::Edge);
        CHECK(of({.down = BtnZR, .reacted = true}) == S::Tab);
        CHECK(of({.down = BtnA, .reacted = true}) == S::Open);
        CHECK(of({.down = BtnA}) == S::None);
        CHECK(of({.down = BtnB, .reacted = true}) == S::Back);
        CHECK(of({.down = BtnR, .reacted = true, .opened = true}) == S::Open);
        CHECK(of({.down = BtnB, .reacted = true, .closed = true}) == S::Back);
        CHECK(of({.down = BtnA, .reacted = true, .flipped = 1}) == S::On);
        CHECK(of({.tapped = true, .reacted = true, .flipped = 0}) == S::Off);
        CHECK(of({.tapped = true, .reacted = true}) == S::Move);
        CHECK(of({.reacted = true}) == S::None);  // the page changed by itself
        SoundGate gate;  // held at the end of a row: once
        CHECK(gate.pass(S::Edge, 1000) == S::Edge);
        CHECK(gate.pass(S::Edge, 1400) == S::None);
        CHECK(gate.pass(S::Edge, 1480) == S::None);
        CHECK(gate.pass(S::Move, 1500) == S::Move);
        CHECK(gate.pass(S::Edge, 2000) == S::Edge);
        std::ifstream wav(std::string(LTNX_ROMFS) + "/" + kSoundFile, std::ios::binary);
        const std::string file((std::istreambuf_iterator<char>(wav)), {});
        CHECK(file.size() > size_t(kWavHeader) && file.starts_with("RIFF"));
        int end = 0;
        const int styles = int(soundStyles().size()), each = int(S::None);
        for (int i = 0; i < styles * each; ++i) {
            const SoundClip c = soundClip(S(i % each), i / each);
            CHECK(c.count > 0 && c.from >= end);  // one after the other, none over the next
            end = c.from + c.count;
            CHECK(size_t(kWavHeader) + size_t(end) * 2 <= file.size());
        }
        CHECK(soundClip(S::None, 0).count == 0 && soundClip(S::Move, styles).count == 0 && soundClip(S::Move, -1).count == 0);
        AppSettings s, back;
        CHECK(s.sounds && s.soundStyle == 0 && s.soundVolume == 50);
        {  // the mixer for Frame Tap: twice the rate, both sides, never past the loudest, and it ends
            const int16_t a[] = {1000, 3000}, loud[] = {30000, 30000, 30000};
            SoundMixer m;
            int16_t out[16];
            CHECK(!m.busy());
            m.play(a, 0, 1);
            CHECK(!m.busy());
            m.play(a, 2, 0.5f);
            m.mix(out, 3);
            CHECK(m.busy() && out[0] == 500 && out[1] == 500 && out[2] == 1000 && out[3] == 1000 && out[4] == 1500);
            m.mix(out, 8);
            CHECK(!m.busy() && out[0] == 750 && out[2] == 0 && out[15] == 0);
            for (int i = 0; i < 20; ++i) m.play(loud, 3, 1);
            m.mix(out, 2);
            CHECK(m.busy() && out[0] == 32767 && out[3] == 32767);
            m.mix(out, 8);
            CHECK(!m.busy());
        }
        for (int i = 0; i < int(launchStyles().size()); ++i) {
            s.launchStyle = i;
            CHECK(parseAppSettings(serializeAppSettings(s), back) && back.launchStyle == i);
        }
        for (const char* wrong : {"{\"launchStyle\": \"Polka\"}", "{\"launchStyle\": 7}"}) {
            AppSettings read;
            CHECK(parseAppSettings(wrong, read) && read.launchStyle == 0);
        }
        s.sounds = false, s.soundStyle = 1, s.soundVolume = 60;
        CHECK(parseAppSettings(serializeAppSettings(s), back) && !back.sounds && back.soundStyle == 1 && back.soundVolume == 60);
        CHECK(s.music == kMusicOurs && s.musicVolume == 40 && !s.musicShuffle);
        CHECK(s.ownSongs == -1 && serializeAppSettings(s).find("ownSongs") == std::string::npos);
        for (const int has : {0, 1}) {
            s.ownSongs = has;
            CHECK(parseAppSettings(serializeAppSettings(s), back) && back.ownSongs == has);
        }
        s.ownSongs = -1;
        for (int i = 0; i < int(musicModes().size()); ++i) {
            s.music = i, s.musicSong = "\"\xC3\xA9\" & 1", s.musicShuffle = i & 1, s.musicVolume = 80;
            CHECK(parseAppSettings(serializeAppSettings(s), back) && back.music == i && back.musicSong == s.musicSong && back.musicShuffle == s.musicShuffle && back.musicVolume == 80);
        }
        AppSettings odd;
        CHECK(parseAppSettings("{\"music\": \"Polka\", \"musicVolume\": 7}", odd) && odd.music == kMusicOurs && odd.musicVolume == 40);
        CHECK(parseAppSettings("{\"soundVolume\": 5000}", odd) && odd.soundVolume == 50);
        CHECK(parseAppSettings("{\"soundStyle\": 2}", odd) && odd.soundStyle == 0);
        CHECK(parseAppSettings("{\"soundStyle\": \"Polka\"}", odd) && odd.soundStyle == 0);
        for (int i = 0; i < styles; ++i) {
            s.soundStyle = i;
            CHECK(parseAppSettings(serializeAppSettings(s), back) && back.soundStyle == i);
        }
        for (const char* gone : {"{\"soundStyle\": 1}", "{\"soundStyle\": \"DnB\"}"}) CHECK(parseAppSettings(gone, odd) && odd.soundStyle == 0);  // DnB, until 0.9.24
    }
    std::printf("config: all checks passed\n");
    return 0;
}
