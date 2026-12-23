// Tile grid geometry, as in the mockup: 6 rows of 70 px cells, 8 px gaps,
// tiles placed column by column in the first free spot (CSS grid-auto-flow:
// column dense), groups side by side 48 px apart.
#pragma once

#include <string>
#include <vector>

namespace ltnx {

enum class TileSize { Small, Medium, Wide, Large };

struct Span {
    int cols, rows;
};
Span spanOf(TileSize s);
const char* sizeName(TileSize s);         // "small", "medium", "wide", "large"
bool parseSize(const std::string& s, TileSize& out);

constexpr int kGridRows = 6;
constexpr float kCell = 70;
constexpr float kGap = 8;
constexpr float kPitch = kCell + kGap;
constexpr float kGroupGap = 48;
constexpr float kStripPad = 72;     // left and right padding of the strip
constexpr float kGroupHeader = 38;  // 30 px name + 8 px margin

struct Cell {
    int col, row;
};

// Grid cell of each tile, in order. columns = width of the group in cells.
struct GroupGrid {
    std::vector<Cell> cells;
    int columns = 0;
};
GroupGrid placeTiles(const std::vector<TileSize>& sizes, int rows = kGridRows);

struct Rect {
    float x, y, w, h;
    float cx() const { return x + w / 2; }
    float cy() const { return y + h / 2; }
};

// Index of the tile to focus when moving (dx, dy) from tile `from`, or -1.
// The mockup's scoring: distance along the direction plus twice the sideways offset.
int moveFocus(const std::vector<Rect>& tiles, int from, int dx, int dy);

}  // namespace ltnx
