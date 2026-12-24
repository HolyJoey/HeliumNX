#!/usr/bin/env bash
# Copyright (C) 2026 HolyJoey
# SPDX-License-Identifier: GPL-3.0-only
# Build HolyLauncher.
#   ./build.sh switch   -> build/switch/HolyLauncher.nro
#   ./build.sh pc       -> build/pc/holylauncher-pc, then runs the tests
#   ./build.sh          -> both
# Uses devkitPro from $DEVKITPRO if installed, otherwise the official
# devkitpro/devkita64 container through podman or docker.
set -euo pipefail
cd "$(dirname "$0")"
what="${1:-all}"

build_switch() {
    if [[ -n "${DEVKITPRO:-}" && -x "$DEVKITPRO/portlibs/switch/bin/aarch64-none-elf-cmake" ]]; then
        "$DEVKITPRO/portlibs/switch/bin/aarch64-none-elf-cmake" -S . -B build/switch
        cmake --build build/switch -j"$(nproc)"
    else
        local engine
        engine="$(command -v podman || command -v docker || true)"
        [[ -n "$engine" ]] || { echo "Install devkitPro or podman/docker" >&2; exit 1; }
        "$engine" run --rm -v "$PWD":/src:Z -w /src docker.io/devkitpro/devkita64:latest bash -c '
            /opt/devkitpro/portlibs/switch/bin/aarch64-none-elf-cmake -S . -B build/switch &&
            cmake --build build/switch -j"$(nproc)"'
    fi
    ls -l build/switch/HolyLauncher.nro
}

build_pc() {
    cmake -S . -B build/pc
    cmake --build build/pc -j"$(nproc)"
    ctest --test-dir build/pc --output-on-failure
}

case "$what" in
    switch) build_switch ;;
    pc) build_pc ;;
    all) build_pc; build_switch ;;
    *) echo "usage: $0 [switch|pc]" >&2; exit 1 ;;
esac
