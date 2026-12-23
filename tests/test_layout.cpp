// Tile placement must match the mockup's CSS grid (column dense, 6 rows).
#include <cstdio>
#include <vector>

#include "core/layout.hpp"

using namespace ltnx;
static int g_failed = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "%s:%d: FAIL: %s\n", __FILE__, __LINE__, #cond); \
            ++g_failed;                                                          \
        }                                                                        \
    } while (0)

static bool at(const GroupGrid& g, size_t i, int col, int row) {
    return i < g.cells.size() && g.cells[i].col == col && g.cells[i].row == row;
}

int main() {
    using S = TileSize;
    // The mockup's "Games" group: l, w, w, m, m, m, s, s, s, s.
    GroupGrid g = placeTiles({S::Large, S::Wide, S::Wide, S::Medium, S::Medium, S::Medium,
                              S::Small, S::Small, S::Small, S::Small});
    CHECK(at(g, 0, 0, 0));  // large, top left
    CHECK(at(g, 1, 0, 4));  // wide under it
    CHECK(at(g, 2, 4, 0));  // wide, next column block
    CHECK(at(g, 3, 4, 2));
    CHECK(at(g, 4, 4, 4));
    CHECK(at(g, 5, 6, 2));
    CHECK(at(g, 6, 6, 4));
    CHECK(at(g, 7, 6, 5));
    CHECK(at(g, 8, 7, 4));
    CHECK(at(g, 9, 7, 5));
    CHECK(g.columns == 8);

    // "Homebrew": m, m, m, w, w, m, m -> dense fills the gap left of the wides.
    GroupGrid h = placeTiles({S::Medium, S::Medium, S::Medium, S::Wide, S::Wide, S::Medium, S::Medium});
    CHECK(at(h, 0, 0, 0) && at(h, 1, 0, 2) && at(h, 2, 0, 4));
    CHECK(at(h, 3, 2, 0) && at(h, 4, 2, 2));
    CHECK(at(h, 5, 2, 4) && at(h, 6, 4, 4));
    CHECK(h.columns == 6);

    CHECK(placeTiles({}).columns == 0);

    // Focus: a 2x2 block of medium tiles.
    std::vector<Rect> r = {{0, 0, 148, 148}, {0, 156, 148, 148}, {156, 0, 148, 148}, {156, 156, 148, 148}};
    CHECK(moveFocus(r, 0, 1, 0) == 2);
    CHECK(moveFocus(r, 0, 0, 1) == 1);
    CHECK(moveFocus(r, 3, -1, 0) == 1);
    CHECK(moveFocus(r, 3, 0, -1) == 2);
    CHECK(moveFocus(r, 0, -1, 0) == -1);  // nothing to the left
    CHECK(moveFocus(r, 0, 0, -1) == -1);

    TileSize t;
    CHECK(parseSize("wide", t) && t == S::Wide);
    CHECK(!parseSize("huge", t));

    if (g_failed) {
        std::fprintf(stderr, "%d check(s) failed\n", g_failed);
        return 1;
    }
    std::printf("layout: all checks passed\n");
    return 0;
}
