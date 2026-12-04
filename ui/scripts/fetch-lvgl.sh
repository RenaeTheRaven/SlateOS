#!/usr/bin/env bash
# LVGL, pinned, into ui/build/lvgl: fetched rather than vendored (MIT; the
# commit below is the v9.2.2 tag, checked after the clone).
set -euo pipefail
UI="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TAG=v9.2.2
COMMIT=7f07a129e8d77f4984fff8e623fd5be18ff42e74
DIR="$UI/build/lvgl"

if [ -d "$DIR/.git" ]; then
    have=$(git -C "$DIR" rev-parse HEAD)
    [ "$have" = "$COMMIT" ] && { echo "ok: LVGL $TAG ($COMMIT) in build/lvgl"; exit 0; }
    echo "error: build/lvgl is at $have, not $TAG ($COMMIT) -- remove it and run this again" >&2
    exit 1
fi
mkdir -p "$UI/build"
git -c advice.detachedHead=false clone -q --depth 1 -b "$TAG" https://github.com/lvgl/lvgl.git "$DIR"
have=$(git -C "$DIR" rev-parse HEAD)
[ "$have" = "$COMMIT" ] || { echo "error: $TAG is $have, expected $COMMIT -- not using it" >&2; rm -rf "$DIR"; exit 1; }
echo "ok: LVGL $TAG ($COMMIT) in build/lvgl"
