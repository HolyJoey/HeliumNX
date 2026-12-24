// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// ltnx-scan <sd root>: run the NRO scanner on a mounted SD card and print the result.
#include <cstdio>

#include "core/catalog.hpp"
#include "core/scanner.hpp"

int main(int argc, char** argv) {
    if (argc != 2) {
        std::fprintf(stderr, "usage: %s <sd card root>\n", argv[0]);
        return 2;
    }
    auto nros = ltnx::scanNros(argv[1]);
    for (const auto& n : nros)
        std::printf("%-10s %-40s %-12s %6llu B icon  %s\n", ltnx::nroStatusName(n.status),
                    n.meta.name.empty() ? ("(" + ltnx::nameFromPath(n.path) + ")").c_str() : n.meta.name.c_str(),
                    n.meta.version.c_str(), static_cast<unsigned long long>(n.meta.iconSize), n.path.c_str());
    std::printf("%zu NROs\n", nros.size());
    return 0;
}
