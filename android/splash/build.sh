#!/bin/sh
# The Android edition's boot splash, static, for the tablet's Linux:
#     android/splash/build.sh OUTDIR      ->  OUTDIR/slate-splash
# It is the Linux edition's splash program (ui/tools/slate-splash.c) built
# as its plain variant: the wordmark on black, a bar, and the step the boot
# has reached.  The pictures are made here (python3 with PIL); the compiler
# is the port's container (`sg docker -c` where the session needs it).
set -eu
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="${1:?usage: build.sh OUTDIR}"
mkdir -p "$OUT"
bash "$ROOT/ui/scripts/fetch-lvgl.sh" >/dev/null
GEN="$(mktemp -d)"
trap 'rm -rf "${GEN:?}"' EXIT
python3 "$ROOT/android/splash/make-assets.py" "$GEN"
docker run --rm --user "$(id -u):$(id -g)" -v "$ROOT":/src:ro -v "$GEN":/gen:ro -v "$OUT":/out cascadia-build \
    arm-linux-gnueabihf-gcc -static -O2 -Wall -Wextra -DSLATE_SPLASH_PLAIN -I /gen \
        -o /out/slate-splash /src/ui/tools/slate-splash.c -lm
ls -la "$OUT/slate-splash"
