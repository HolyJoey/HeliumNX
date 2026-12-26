// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// What is behind every screen: the artwork of the selected app, sharp or blurred, or a picture of
// the user's own from /config/HeliumNX/backgrounds, or a plain colour.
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
// The app whose artwork is behind the screens. Changes at once: blurred until the sharp one is there.
// It glides in from the side the selection moved to: -1, 0 or 1 each way.
void setBackdropApp(IconCache& icons, const Platform& p, const AppEntry* e, int fromX = 0, int fromY = 0);
// Loads the artwork and logos of the apps that may be selected next, so that it is there by then: nearest
// first, the first `sharp` of them as the home screen shows them, the others only small and blurred.
void prepareBackdrops(IconCache& icons, const Platform& p, const std::vector<const AppEntry*>& nearest, size_t sharp);
// The last picture of the game that is open behind HeliumNX (1280x720 RGBA): the home screen
// shows it while that game is selected. An empty key: none any more.
void setPausedPicture(NVGcontext* vg, const std::string& key, const std::vector<uint8_t>& rgba);
int pausedPicture(const std::string& key);  // the image, 0 if it is not of this app
enum class Behind {
    Home,       // as the settings say, for a style that is sharp by default
    HomeSoft,   // the same, blurred by default
    Lock,       // the lock screen: blurred, or as the settings say
    LockGame,   // the same with a game open: its artwork as it is, unless the settings say something else
    Page        // calm enough to read a page of text on
};
void drawBackdrop(NVGcontext* vg, Behind where, uint64_t now);
// True while frames are needed for a fade.
bool backdropMoving(uint64_t now);

// A small copy for the gallery; the caller deletes the image. 0 if unreadable.
constexpr int kThumbW = 192, kThumbH = 108;
int loadBackgroundThumb(NVGcontext* vg, const std::string& name);
// Pictures in /config/HeliumNX/backgrounds (.jpg, .jpeg, .png), sorted by name.
std::vector<std::string> listBackgroundPictures(const std::string& sdRoot);
}  // namespace ltnx::ui
