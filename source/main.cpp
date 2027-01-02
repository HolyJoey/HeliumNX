// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// HeliumNX: opens the console's services, shows something at once, runs the App and ends.
#include <cstdlib>
#include <ctime>
#include <new>
#include <string>
#include <string_view>

#include "app.hpp"
#include "core/fs.hpp"
#include "core/i18n.hpp"
#include "core/log.hpp"
#include "platform/console.hpp"
#include "ui/background.hpp"
#include "ui/chrome.hpp"
#include "ui/widgets.hpp"

using namespace ltnx;

namespace {
// What kStartArg says; 0: a normal start.
uint64_t gameToStart(int argc, char** argv) {
    const std::string_view arg = argc > 1 ? argv[argc - 1] : "";
    if (!arg.starts_with(kStartArg)) return 0;
    const std::string id(arg.substr(std::string_view(kStartArg).size()));
    return id.size() == 16 && id.find_first_not_of("0123456789ABCDEF") == std::string::npos ? std::strtoull(id.c_str(), nullptr, 16) : 0;
}
}  // namespace

int main(int argc, char** argv) {
    Platform& p = platform();
    Start start;
    start.at = start.stepAt = p.nowMs();

    fs::setRoot(p.sdRoot());
    log::open();
    std::set_new_handler([] {  // the program ends right after this: the log should say why
        std::set_new_handler(nullptr);
        LOG("memory: nothing left, HeliumNX has to stop");
        log::keep();
    });

    start.system = p.systemInfo();
    const SystemInfo& si = start.system;
    LOG("---- HeliumNX " LTNX_VERSION " start: %s (%s), memory %llu MB total",
        si.appletType, si.appletMode ? "applet mode" : "not an applet",
        static_cast<unsigned long long>(si.memTotal >> 20));

    if (!p.init()) {
        LOG("init failed");
        p.shutdown();
        log::close();
        return 1;
    }
    if (const uint64_t id = gameToStart(argc, argv)) {
        if (NVGcontext* vg = p.beginFrame()) {
            ui::drawStart(vg);
            p.endFrame();
        }
        fs::cleanLaunchOverrides();  // the game HeliumNX runs in is itself again
        p.startOver(id);
        fs::writeFileAtomic(kLaunchNote, "The system did not start the game. Try it from the HOME menu.");
    }
    start.first = !fs::exists("/config/HeliumNX/settings.json") && !fs::exists("/config/HeliumNX/start.json");
    start.settings = loadAppSettings();
    const AppSettings& settings = start.settings;
    // The lock screen, once per boot of the console (not after every app).
    const int64_t onFor = int64_t(p.nowMs() / 1000);
    start.bootTime = int64_t(std::time(nullptr)) - onFor;
    start.bootLock = !start.first && settings.lockScreen && isNewBoot(settings.unlockedBoot, settings.unlockedAfter, start.bootTime, onFor);
    if (settings.usbPc && isNewBoot(settings.usbBoot, settings.usbAfter, start.bootTime, onFor)) {
        LOG("usb: off after a restart");
        start.settings.usbPc = false;
        if (!saveAppSettings(settings)) LOG("config: could not save settings.json");
    }
    // Something at once: everything below takes a moment, and that should not be a black screen.
    // After a restart the lock screen, else the logo.
    if (!start.bootLock) {
        if (NVGcontext* vg = p.beginFrame()) {
            ui::drawStart(vg);
            p.endFrame();
        }
    }
    if (!ui::loadFonts(p.nvg(), p)) LOG("continuing without some fonts");
    ui::applyBackground(p.nvg(), settings);
    if (start.bootLock) {
        p.openServices();  // for the battery
        i18n::init(p.romfsPath("lang"), console().facts().language);
        start.lock.open(settings.motion, true);
        if (NVGcontext* vg = p.beginFrame()) {
            start.lock.draw(vg, p.nowMs(), p.batteryPercent(), {}, settings, false, false);
            p.endFrame();
        }
    }
    start.step(start.bootLock ? "lock screen" : "logo", p.nowMs());
    if (!start.bootLock) {
        p.openServices();
        i18n::init(p.romfsPath("lang"), console().facts().language);
    }
    start.step("services", p.nowMs());
    ui::addSystemFonts(p.nvg(), p);

    const App::End end = App(p, start).run();  // its worker threads end before the GPU goes

    p.shutdown();
    LOG("%s", end == App::End::Closed ? "clean exit" : "clean exit, launching");
    log::close();
    if (end == App::End::Relaunching) {
        p.finishRelaunch();  // the system starts the app with the new settings
        // Still here: it refused. Say so on the next start.
        fs::writeFileAtomic(kLaunchNote, "The system refused the last 4-core or 39-bit launch. Nothing was changed.");
    }
    return 0;
}
