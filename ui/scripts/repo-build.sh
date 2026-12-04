#!/usr/bin/env bash
# Build a Slate Store repository: a static directory to put on any web host
# (GitHub Pages, a release, any HTTPS server), and its signature.
#
#   ui/scripts/repo-build.sh SRC_DIR OUT_DIR KEY.pem
#
# SRC_DIR/<id>/ is one app each:
#   app.manifest   the app's manifest (name=, icon=, color=, exec=, sizes=,
#                  version=, fullscreen=, type=app|game, cover=), exec= and
#                  cover= relative to the package
#   store.meta     the Store's lines for it: category=, summary=,
#                  description=, arch=, boards=, min_ram_mb=, featured=
#   ...            the app's files
#   payload/       optional: if present, only payload/ (plus app.manifest)
#                  is packed -- for apps built elsewhere
#
# OUT_DIR gets packages/<id>-<version>.tar.gz, index.txt (with each
# package's size and SHA-256) and index.txt.sig (Ed25519, by KEY.pem: an
# `openssl genpkey -algorithm ed25519` key).  The iPad trusts the keys in
# ui/target/store-keys/ (in the image: /usr/share/slate/store/keys).
set -euo pipefail
SRC=${1:?usage: repo-build.sh SRC_DIR OUT_DIR KEY.pem}
OUT=${2:?usage}
KEY=${3:?usage}
[ -r "$KEY" ] || { echo "error: no key $KEY" >&2; exit 1; }
mkdir -p "$OUT/packages"
idx="$OUT/index.txt.new"
{
    echo "# Slate Store index, built $(date -u '+%Y-%m-%d %H:%M UTC') by ui/scripts/repo-build.sh"
} > "$idx"
for d in "$SRC"/*/; do
    id=$(basename "$d")
    case "$id" in ''|*[!a-z0-9-]*) echo "skip: '$id' is not an id (a-z, 0-9, -)" >&2; continue ;; esac
    [ -f "$d/app.manifest" ] || { echo "skip: $id has no app.manifest" >&2; continue; }
    get() { sed -n "s/^$1=//p" "$2" | head -n 1; }
    ver=$(get version "$d/app.manifest"); ver=${ver:-0.0.0}
    pkg="packages/$id-$ver.tar.gz"
    tmp=$(mktemp -d)
    cp "$d/app.manifest" "$tmp/"
    if [ -d "$d/payload" ]; then cp -a "$d/payload/." "$tmp/"; else
        (cd "$d" && tar cf - --exclude=store.meta --exclude=app.manifest .) | (cd "$tmp" && tar xf -); fi
    # reproducible: sorted, owner root, the manifest's mtime
    tar --sort=name --owner=0 --group=0 --numeric-owner --mtime="@$(stat -c %Y "$d/app.manifest")" \
        -C "$tmp" -cf - . | gzip -n -9 > "$OUT/$pkg"
    rm -rf "$tmp"
    sum=$(sha256sum "$OUT/$pkg" | cut -d' ' -f1)
    size=$(stat -c %s "$OUT/$pkg")
    {
        echo
        echo "[$id]"
        for k in name icon color type; do v=$(get $k "$d/app.manifest"); [ -n "$v" ] && echo "$k=$v"; done
        echo "version=$ver"
        [ -f "$d/store.meta" ] && grep -E '^(category|summary|description|arch|boards|min_ram_mb|featured)=' "$d/store.meta"
        echo "size=$size"
        echo "url=$pkg"
        echo "sha256=$sum"
    } >> "$idx"
    echo "  $id $ver: $pkg, $size bytes"
done
mv "$idx" "$OUT/index.txt"
openssl pkeyutl -sign -rawin -inkey "$KEY" -in "$OUT/index.txt" -out "$OUT/index.txt.sig.bin"
xxd -p -c 128 "$OUT/index.txt.sig.bin" > "$OUT/index.txt.sig"
rm -f "$OUT/index.txt.sig.bin"
echo "signed: $OUT/index.txt.sig ($(openssl pkey -in "$KEY" -pubout -outform DER | tail -c 32 | xxd -p -c 64 | cut -c1-16)...)"
