#include "core/layout.hpp"

#include <cmath>
#include <limits>

namespace ltnx {

Span spanOf(TileSize s) {
    switch (s) {
        case TileSize::Small: return {1, 1};
        case TileSize::Medium: return {2, 2};
        case TileSize::Wide: return {4, 2};
        case TileSize::Large: return {4, 4};
    }
    return {2, 2};
}

const char* sizeName(TileSize s) {
    switch (s) {
        case TileSize::Small: return "small";
        case TileSize::Medium: return "medium";
        case TileSize::Wide: return "wide";
        case TileSize::Large: return "large";
    }
    return "medium";
}

bool parseSize(const std::string& s, TileSize& out) {
    if (s == "small") out = TileSize::Small;
    else if (s == "medium") out = TileSize::Medium;
    else if (s == "wide") out = TileSize::Wide;
    else if (s == "large") out = TileSize::Large;
    else return false;
    return true;
}

GroupGrid placeTiles(const std::vector<TileSize>& sizes, int rows) {
    GroupGrid g;
    std::vector<std::vector<bool>> used;  // used[col][row]
    auto isFree = [&](int col, int row, Span sp) {
        for (int c = col; c < col + sp.cols; ++c)
            for (int r = row; r < row + sp.rows; ++r)
                if (c < int(used.size()) && used[size_t(c)][size_t(r)]) return false;
        return true;
    };
    for (TileSize s : sizes) {
        Span sp = spanOf(s);
        if (sp.rows > rows) sp.rows = rows;
        // Dense: always search from the first column again.
        for (int col = 0;; ++col) {
            int found = -1;
            for (int row = 0; row + sp.rows <= rows; ++row)
                if (isFree(col, row, sp)) {
                    found = row;
                    break;
                }
            if (found < 0) continue;
            while (int(used.size()) < col + sp.cols) used.emplace_back(size_t(rows), false);
            for (int c = col; c < col + sp.cols; ++c)
                for (int r = found; r < found + sp.rows; ++r) used[size_t(c)][size_t(r)] = true;
            g.cells.push_back({col, found});
            break;
        }
    }
    g.columns = int(used.size());
    return g;
}

int moveFocus(const std::vector<Rect>& tiles, int from, int dx, int dy) {
    if (from < 0 || from >= int(tiles.size())) return tiles.empty() ? -1 : 0;
    const float fx = tiles[size_t(from)].cx(), fy = tiles[size_t(from)].cy();
    int best = -1;
    float bestScore = std::numeric_limits<float>::infinity();
    for (int i = 0; i < int(tiles.size()); ++i) {
        if (i == from) continue;
        float ddx = tiles[size_t(i)].cx() - fx, ddy = tiles[size_t(i)].cy() - fy;
        float along = ddx * float(dx) + ddy * float(dy);
        float off = std::fabs(ddx * float(dy)) + std::fabs(ddy * float(dx));
        if (along > 8 && along + off * 2 < bestScore) {
            bestScore = along + off * 2;
            best = i;
        }
    }
    return best;
}

}  // namespace ltnx
