// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Pictures in memory: decode, crop, shrink, blur and encode. No GPU, so tests can use it.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ltnx {

struct Pixels {
    int w = 0, h = 0;
    std::vector<uint8_t> rgba;
    bool noMemory = false;  // empty because there was no room for it
    bool empty() const { return rgba.empty(); }
};

// Is there memory for this many bytes in one piece, and a little for everybody else? A `new` that finds none ends the
// whole program, and as the HOME menu that takes the console's apps along: ask before anything large. The functions
// below do, and give an empty picture back when there is none.
bool memoryFor(size_t bytes);

// PNG or JPEG. Empty if it cannot be read or is larger than 4096 x 4096.
Pixels decodePicture(const uint8_t* data, size_t size);
// Fills w x h, cutting off what sticks out. focusX and focusY (0-1) say which part stays, zoom (1 or more) how much of it.
// Never larger than the source: a small picture gives a smaller result of the same shape.
Pixels cropTo(const Pixels& src, int w, int h, float focusX = 0.5f, float focusY = 0.5f, float zoom = 1);
// The whole picture, at most w x h. Clear pixels do not darken the edges.
Pixels fitInto(const Pixels& src, int w, int h);
// The same in the middle of a clear square.
Pixels fitSquare(const Pixels& src, int side);
// Cuts away clear edges (logos often have wide ones).
Pixels trimClear(const Pixels& src);
// A logo saved as a JPEG lost its see-through parts: they became black or white. When there is nothing else
// all around it, that is made clear again, up to the logo. Black or white inside the logo stays.
void clearBackground(Pixels& p);
// A soft blur (three box blurs).
void blur(Pixels& p, int radius);
// Which part of a very wide picture to keep: 0-1 for cropTo. Puts the busiest part right of the
// middle, because the logo and buttons are on the left.
float busiestX(const Pixels& src, int w, int h);

std::string toJpeg(const Pixels& p, int quality);
std::string toPng(const Pixels& p);

}  // namespace ltnx
