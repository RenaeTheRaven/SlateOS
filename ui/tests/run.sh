#!/usr/bin/env bash
# Host-side tests of Cascadia UI's pure parts, built with this machine's cc
# against the pinned LVGL headers (nothing of LVGL is linked).
set -euo pipefail
UI="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$UI"
bash scripts/fetch-lvgl.sh >/dev/null
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
cc -O1 -Wall -DLV_CONF_INCLUDE_SIMPLE -I. -Ibuild/lvgl -Isrc -D_GNU_SOURCE \
    tests/test-weather.c src/ui/live.c src/ui/weather.c -lm -o "$out/test-weather"
"$out/test-weather" tests/data
