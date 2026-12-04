#!/usr/bin/env bash
# PocketSphinx 5.0.4 (BSD-2): AURA's offline speech recognition
# (tools/aura-listen.c), pinned by SHA-256.  Its sources are compiled
# straight into aura-listen (no cmake): the two config headers cmake would
# make are written here.  The US English acoustic model and dictionary go
# into the image (/usr/share/slate/aura/), ~9.6 MB.
set -euo pipefail
UI="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
V=5.0.4
SHA256=9acd63cfdc76bbc85b7b6c6610b7a9cf30c79d5b36a31de7dc2f969e962653d7
D="$UI/build/third_party/pocketsphinx"
S="$D/pocketsphinx-$V"
if [ ! -s "$S/src/pocketsphinx.c" ]; then
    mkdir -p "$D"
    curl -fsSL -o "$D/ps-$V.tar.gz" "https://github.com/cmusphinx/pocketsphinx/archive/refs/tags/v$V.tar.gz"
    echo "$SHA256  $D/ps-$V.tar.gz" | sha256sum -c --quiet - || { rm -f "$D/ps-$V.tar.gz"; echo "error: PocketSphinx's hash does not match" >&2; exit 1; }
    tar -C "$D" -xzf "$D/ps-$V.tar.gz"
fi
mkdir -p "$D/cfg/include/pocketsphinx"
cat > "$D/cfg/config.h" <<'H'
#define HAVE_LONG_LONG 1
#define HAVE_POPEN 1
#define HAVE_SNPRINTF 1
#define HAVE_SYS_STAT_H 1
#define HAVE_SYS_TYPES_H 1
#define HAVE_UNISTD_H 1
#define HAVE_INTTYPES_H 1
#define HAVE_STDINT_H 1
#define SIZEOF_LONG 4
#define SIZEOF_LONG_LONG 8
#define PACKAGE_NAME "pocketsphinx"
#define PACKAGE_VERSION "5.0.4"
H
cat > "$D/cfg/include/pocketsphinx/sphinx_config.h" <<'H'
#define HAVE_STDINT_H 1
#define SIZEOF_LONG 4
#define HAVE_LONG_LONG 1
#define SIZEOF_LONG_LONG 8
H
sed -n '/add_library(pocketsphinx/,/)/p' "$S/src/CMakeLists.txt" | grep '\.c' | tr -d ' ' | sed "s|^|build/third_party/pocketsphinx/pocketsphinx-$V/src/|" > "$D/sources.txt"
echo "ok: PocketSphinx $V ($(wc -l < "$D/sources.txt") sources)"
