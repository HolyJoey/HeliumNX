// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// HeliumNX: opens the console's services, shows something at once, runs the App and ends.
#include <ctime>
#include <new>

#include "app.hpp"
#include "core/fs.hpp"
#include "core/log.hpp"
#include "ui/background.hpp"
#include "ui/chrome.hpp"
#include "ui/widgets.hpp"

using namespace ltnx;

int main(int, char**) {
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
    start.first = !fs::exists("/config/HeliumNX/settings.json") && !fs::exists("/config/HeliumNX/start.json");
    start.settings = loadAppSettings();
    const AppSettings& settings = start.settings;
    // The lock screen, once per boot of the console (not after every app).
    const int64_t onFor = int64_t(p.nowMs() / 1000);
    start.bootTime = int64_t(std::time(nullptr)) - onFor;
    start.bootLock = !start.first && settings.lockScreen && isNewBoot(settings, start.bootTime, onFor);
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
        start.lock.open(settings.motion, true);
        if (NVGcontext* vg = p.beginFrame()) {
            start.lock.draw(vg, p.nowMs(), p.batteryPercent(), {}, settings, false, false);
            p.endFrame();
        }
    }
    start.step(start.bootLock ? "lock screen" : "logo", p.nowMs());
    if (!start.bootLock) p.openServices();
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
