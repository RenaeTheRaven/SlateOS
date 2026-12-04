#!/usr/bin/env bash
# Build build/cascadia-ui for ARMv7 in the project's build image
# (devices/a5's cascadia-build: Ubuntu's arm-linux-gnueabihf-gcc).  Static:
# the iPad's root is Alpine (musl), and a static binary does not care.
#
#   ui/scripts/build.sh            build
#   ui/scripts/build.sh clean      remove the objects
set -euo pipefail
UI="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
REPO="$(cd "$UI/.." && pwd)"
IMAGE="${IMAGE:-cascadia-build}"

bash "$UI/scripts/fetch-lvgl.sh"
# the assets on this machine (PIL): icons, logo, wallpaper
bash "$UI/scripts/fetch-lucide.sh"
bash "$UI/scripts/fetch-monocypher.sh"
bash "$UI/scripts/fetch-stb.sh"
bash "$UI/scripts/fetch-pocketsphinx.sh"
python3 "$UI/scripts/make-assets.py" "$UI/build/gen"
# AURA's recorded lines (assets/aura/*.mp3 at the repository's top, supplied
# artwork, not in git): WAV for aplay, 22050 Hz mono
AV="$(cd "$UI/.." && pwd)/assets/aura"
mkdir -p "$UI/build/gen/aura"
if [ -d "$AV" ] && command -v ffmpeg >/dev/null 2>&1; then
    for n in Welcome Listen Thinking offline admin_required; do
        out="$UI/build/gen/aura/$(echo "$n" | tr 'A-Z' 'a-z').wav"
        [ -s "$AV/$n.mp3" ] || { echo "note: no $AV/$n.mp3"; continue; }
        [ "$out" -nt "$AV/$n.mp3" ] || ffmpeg -v error -y -i "$AV/$n.mp3" -ar 22050 -ac 1 -c:a pcm_s16le "$out"
    done
    echo "ok: AURA's voice ($(ls "$UI/build/gen/aura" | wc -l) lines)"
else
    echo "note: AURA's voice left out (no $AV, or no ffmpeg)"
fi
docker image inspect "$IMAGE" >/dev/null 2>&1 \
    || { echo "error: no $IMAGE image -- ./cascadia k93 image builds it" >&2; exit 1; }
user=()
[ "$(uname -s)" = Linux ] && user=(--user "$(id -u):$(id -g)")
# the whole repository, so that git describe sees it
# CASCADIA_UI_VERSION=v0.1.0 names a release; otherwise git describe
version=${CASCADIA_UI_VERSION:-$(git -C "$REPO" describe --always --dirty 2>/dev/null || echo unknown)}
docker run --rm "${user[@]}" -v "$REPO":/repo -w /repo/ui "$IMAGE" \
    make -j"$(nproc)" VERSION="$version" "$@"
