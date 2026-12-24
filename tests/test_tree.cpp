// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// The free list of the GPU memory pool (nanovg-deko3d's red-black tree): random
// inserts and removes against std::multiset, with the tree's rules checked.
#include <cstdio>
#include <cstdlib>
#include <random>
#include <set>
#include <vector>

#include "nanovg/framework/CIntrusiveTree.h"

struct Item {
    CIntrusiveTreeNode node;
    unsigned size;
    bool operator<(const Item& o) const { return size < o.size; }
};
using Tree = CIntrusiveTree<Item, &Item::node>;

static void fail(const char* what, int step) {
    std::printf("FAIL: %s at step %d\n", what, step);
    std::exit(1);
}

// Black height, or exits on a broken link, a red node with a red child, or uneven blacks.
static int check(const CIntrusiveTreeNode* n, const CIntrusiveTreeNode* parent, int step) {
    if (!n) return 1;
    if (n->getParent() != parent) fail("wrong parent", step);
    if (n->isRed() && parent && parent->isRed()) fail("two reds", step);
    const int l = check(n->left(), n, step), r = check(n->right(), n, step);
    if (l != r) fail("uneven", step);
    return l + n->isBlack();
}

int main() {
    std::mt19937 rng(1);
    for (int round = 0; round < 200; ++round) {
        Tree tree;
        std::multiset<unsigned> want;
        std::vector<Item*> in;
        for (int step = 0; step < 600; ++step) {
            if (in.empty() || rng() % 100 < (step < 300 ? 60 : 35)) {
                auto* it = new Item {{}, unsigned(rng() % 50)};
                tree.insert(it, true), want.insert(it->size), in.push_back(it);
            } else {
                const size_t i = rng() % in.size();
                tree.remove(in[i]), want.erase(want.find(in[i]->size));
                delete in[i];
                in[i] = in.back(), in.pop_back();
            }
            auto w = want.begin();
            const CIntrusiveTreeNode* root = nullptr;
            for (Item* i = tree.first(); i; i = tree.next(i), ++w) {
                if (w == want.end() || *w != i->size) fail("wrong order or content", step);
                root = &i->node;
            }
            if (w != want.end()) fail("lost items", step);
            while (root && root->getParent()) root = root->getParent();
            check(root, nullptr, step);
        }
        for (auto* i : in) delete i;
    }
    std::printf("tree: all checks passed\n");
}
