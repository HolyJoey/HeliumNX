#!/usr/bin/env bash
# Copyright (C) 2026 HolyJoey
# SPDX-License-Identifier: GPL-3.0-only
# Signs a release: writes HeliumNX.nro.sig next to the .nro. Both go with the release on GitHub.
#   tools/sign_release.sh 0.9.15 build/switch/HeliumNX.nro
# The secret key is only on the maker's computer. A new one:
#   openssl genpkey -algorithm ed25519 -out signing-key.pem
# and its public half goes in source/core/release.cpp.
set -euo pipefail
version="${1:?which version?}"
nro="${2:?which file?}"
key="${HELIUMNX_KEY:-$HOME/.config/heliumnx/signing-key.pem}"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
sum="$(sha256sum < "$nro" | cut -d' ' -f1)"
printf 'HeliumNX %s\n%s\n' "$version" "$sum" > "$work/text"
openssl pkeyutl -sign -rawin -inkey "$key" -in "$work/text" -out "$work/sig"
openssl pkeyutl -verify -rawin -inkey "$key" -in "$work/text" -sigfile "$work/sig" > /dev/null
od -An -v -tx1 "$work/sig" | tr -d ' \n' > "$nro.sig"
echo >> "$nro.sig"
echo "Signed HeliumNX $version ($sum)"
