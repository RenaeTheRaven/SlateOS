#!/usr/bin/env bash
# stb_image (public domain / MIT): PNG, JPEG and BMP for tools/slate-image.c,
# pinned by commit and SHA-256.
set -euo pipefail
UI="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
C=f58f558c120e9b32c217290b80bad1a0729fbb2c     # v2.30
SHA256=594c2fe35d49488b4382dbfaec8f98366defca819d916ac95becf3e75f4200b3
D="$UI/build/third_party/stb"
F="$D/stb_image.h"
if [ -s "$F" ] && echo "$SHA256  $F" | sha256sum -c --quiet - 2>/dev/null; then echo "ok: stb_image v2.30"; exit 0; fi
mkdir -p "$D"
curl -fsSL -o "$F.new" "https://raw.githubusercontent.com/nothings/stb/$C/stb_image.h"
echo "$SHA256  $F.new" | sha256sum -c --quiet - || { rm -f "$F.new"; echo "error: stb_image's hash does not match" >&2; exit 1; }
mv "$F.new" "$F"
echo "ok: stb_image v2.30"
