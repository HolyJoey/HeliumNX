// The Start and All apps background: a colour, a pattern, or the user's picture
// from /config/TilesNX/backgrounds (Settings > Personalize).
#pragma once

#include <nanovg.h>

#include <string>
#include <vector>

#include "core/config.hpp"

namespace ltnx::ui {

// Photos that ship with TilesNX (romfs:/wallpapers, listed in index.txt as
// file|name|credit). AppSettings::picture holds "photo:<file>" for these.
struct BundledPhoto {
    std::string id, name, credit;
};
void loadBundledPhotos(const std::string& dir);  // once at startup, before applyBackground
const std::vector<BundledPhoto>& bundledPhotos();
const BundledPhoto* findBundledPhoto(const std::string& id);  // nullptr for the user's own pictures

// Sets the colour and loads the picture (once per change). Main thread only.
void applyBackground(NVGcontext* vg, const AppSettings& s);
// The lock screen's own picture: loaded while it shows ("" frees it, and then
// the Start background is drawn instead).
void loadLockBackground(NVGcontext* vg, const std::string& picture);
void drawLockBackground(NVGcontext* vg);
// A small copy for the gallery; the caller deletes the image. 0 if unreadable.
constexpr int kThumbW = 192, kThumbH = 108;
int loadBackgroundThumb(NVGcontext* vg, const std::string& name);
// Pictures in /config/TilesNX/backgrounds (.jpg, .jpeg, .png), sorted by name.
std::vector<std::string> listBackgroundPictures(const std::string& sdRoot);
// Draws it into x, y, w, h (the whole screen by default). parallax 0..1: how
// far along the content is scrolled; a picture moves a little with it.
void drawBackgroundIn(NVGcontext* vg, float x, float y, float w, float h, float parallax, const AppSettings* preview = nullptr);

}  // namespace ltnx::ui
