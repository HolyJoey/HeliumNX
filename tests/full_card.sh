#!/usr/bin/env bash
# Copyright (C) 2026 HolyJoey
# SPDX-License-Identifier: GPL-3.0-only
# Runs a test on a card of 2 MB: a file system in memory that only this test sees. 77: not possible here.
set -eu
unshare -rm true 2> /dev/null || exit 77
dir="$(mktemp -d)"
trap 'rmdir "$dir"' EXIT
unshare -rm bash -c 'mount -t tmpfs -o size=2m full "$1" && "$2" "$1"' full "$dir" "$1"
