// What is behind every screen: the artwork of the selected app, sharp or blurred, or a wallpaper
// (a photo, a drawn scene, a pattern, or a picture from /config/HolyLauncher/backgrounds), or a plain colour.
#pragma once

#include <nanovg.h>

#include <string>
#include <vector>

#include "core/catalog.hpp"
#include "core/config.hpp"
#include "gfx/icon_cache.hpp"
#include "platform/platform.hpp"

namespace ltnx::ui {

// Photos that ship with HolyLauncher (romfs:/wallpapers, listed in index.txt as
// file|name|credit). AppSettings::picture holds "photo:<file>" for these.
struct BundledPhoto {
    std::string id, name, credit;
};
void loadBundledPhotos(const std::string& dir);  // once at startup, before applyBackground
const std::vector<BundledPhoto>& bundledPhotos();
const BundledPhoto* findBundledPhoto(const std::string& id);  // nullptr for the user's own pictures

// Sets the colour and loads the picture (once per change). Main thread only.
void applyBackground(NVGcontext* vg, const AppSettings& s);
// The lock screen's own picture: loaded while it shows ("" frees it).
void loadLockBackground(NVGcontext* vg, const std::string& picture);
bool hasLockBackground();
void drawLockBackground(NVGcontext* vg);

// The app whose artwork is behind the screens. Changes fade, once the new picture is there.
void setBackdropApp(IconCache& icons, const Platform& p, const AppEntry* e, uint64_t now);
enum class Behind {
    Home,       // as the settings say, for a style that is sharp by default
    HomeSoft,   // the same, blurred by default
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
// Draws the wallpaper into x, y, w, h.
void drawWallpaper(NVGcontext* vg, float x, float y, float w, float h, const AppSettings* preview = nullptr);

}  // namespace ltnx::ui
