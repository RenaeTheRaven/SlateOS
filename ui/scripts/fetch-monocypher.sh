#!/usr/bin/env bash
# Monocypher (CC0 / BSD-2): Ed25519 for slate-verify, pinned by its SHA-512.
set -euo pipefail
UI="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
V=4.0.2
SHA512=bf275d4c53ff94af6cdc723a4e002e9f080f4d1436c86c76bb37870b34807f1d7b32331d8ff8a1aeb369e946f3769021e03e63efac25b82efc5abf54dc084714
D="$UI/build/third_party/monocypher"
[ -s "$D/monocypher-$V/src/optional/monocypher-ed25519.c" ] && { echo "ok: Monocypher $V"; exit 0; }
mkdir -p "$D"
curl -fsSL -o "$D/monocypher-$V.tar.gz" "https://monocypher.org/download/monocypher-$V.tar.gz"
echo "$SHA512  $D/monocypher-$V.tar.gz" | sha512sum -c --quiet - || { rm -f "$D/monocypher-$V.tar.gz"; echo "error: Monocypher's hash does not match" >&2; exit 1; }
tar -C "$D" -xzf "$D/monocypher-$V.tar.gz" monocypher-$V/src monocypher-$V/LICENCE.md
echo "ok: Monocypher $V"
