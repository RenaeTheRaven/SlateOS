#!/usr/bin/env bash
# Lucide's icon font (ISC), pinned and checked against npm's integrity hash,
# into ui/build/third_party/lucide -- what scripts/make-assets.py draws from.
set -euo pipefail
UI="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
V=1.82.0
D="$UI/build/third_party/lucide"
[ -s "$D/package/font/lucide.ttf" ] && { echo "ok: Lucide $V in build/third_party/lucide"; exit 0; }
mkdir -p "$D"
curl -fsS -o "$D/lucide-static-$V.tgz" "https://registry.npmjs.org/lucide-static/-/lucide-static-$V.tgz"
want=$(curl -fsS "https://registry.npmjs.org/lucide-static/$V" | python3 -I -c "import json,sys; print(json.load(sys.stdin)['dist']['integrity'])")
got="sha512-$(openssl dgst -sha512 -binary "$D/lucide-static-$V.tgz" | base64 -w0)"
[ "$want" = "$got" ] || { echo "error: lucide-static $V does not match npm's integrity hash" >&2; rm -f "$D/lucide-static-$V.tgz"; exit 1; }
tar -C "$D" -xzf "$D/lucide-static-$V.tgz" package/font/lucide.ttf package/font/codepoints.json package/LICENSE
echo "ok: Lucide $V in build/third_party/lucide"
