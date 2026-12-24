// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// What is behind every screen: the artwork of the selected app, sharp or blurred, or a picture of
// the user's own from /config/HolyLauncher/backgrounds, or a plain colour.
#pragma once

#include <nanovg.h>

#include <string>
#include <vector>

#include "core/catalog.hpp"
#include "core/config.hpp"
#include "gfx/icon_cache.hpp"
#include "platform/platform.hpp"

namespace ltnx::ui {

// Sets the colour and loads the picture (once per change). Main thread only.
void applyBackground(NVGcontext* vg, const AppSettings& s);
// The app whose artwork is behind the screens. Changes fade, once the new picture is there.
void setBackdropApp(IconCache& icons, const Platform& p, const AppEntry* e, uint64_t now);
// The last picture of the game that is open behind HolyLauncher (1280x720 RGBA): the home screen
// shows it while that game is selected. An empty key: none any more.
void setPausedPicture(NVGcontext* vg, const std::string& key, const std::vector<uint8_t>& rgba);
int pausedPicture(const std::string& key);  // the image, 0 if it is not of this app
enum class Behind {
    Home,       // as the settings say, for a style that is sharp by default
    HomeSoft,   // the same, blurred by default
    Lock,       // the lock screen: blurred
    LockGame,   // the same with a game open: its artwork as it is
    Page        // calm enough to read a page of text on
};
void drawBackdrop(NVGcontext* vg, Behind where, uint64_t now);
// True while frames are needed: a fade, or a picture that is about to be asked for.
bool backdropMoving(uint64_t now);
int backdropWakeMs(uint64_t now);  // until backdropMoving() can turn true by itself; -1: not

// A small copy for the gallery; the caller deletes the image. 0 if unreadable.
constexpr int kThumbW = 192, kThumbH = 108;
int loadBackgroundThumb(NVGcontext* vg, const std::string& name);
// Pictures in /config/HolyLauncher/backgrounds (.jpg, .jpeg, .png), sorted by name.
std::vector<std::string> listBackgroundPictures(const std::string& sdRoot);
}  // namespace ltnx::ui
