#!/usr/bin/env bash
#
# The launcher's repair-before-mount, in the emulator, on images a simulated
# power cut produced (cut-test.sh keeps a few of the failures).
#
#   fsck-test.sh IMAGE NAME     start the emulator's Linux with a copy of
#                               IMAGE as its data disk, run `slate-android
#                               start`, report what it did with /data
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
OUT="${OUT:-/mnt/development/SlateAndroid/storage-test}"
img="${1:?an image}"; name="${2:?a name}"
W="$OUT/$name"; mkdir -p "$W"
export INSTANCE="${INST:-3}" WORK="$W" AUTOSTART=0
"$REPO/android/qemu/run.sh" stop >/dev/null 2>&1 || true
cp --sparse=always "$img" "$W/data.img"
before=$(sha256sum "$W/data.img" | cut -d' ' -f1)
"$REPO/android/qemu/run.sh" start >/dev/null
q() { "$REPO/android/qemu/run.sh" ssh "$@"; }
n=0; until q true 2>/dev/null; do n=$((n + 1)); [ $n -lt 90 ] || { echo "the emulator did not answer" >&2; exit 1; }; sleep 2; done
{
    echo "== $name: $(basename "$img")"
    q '/usr/local/bin/slate-android start 2>&1 | grep -E "data|store" ; sleep 8; /usr/local/bin/slate-android status 2>&1 | grep -E "^Android|data|/android/data"; cat /run/slate-android/data-fsck.log 2>/dev/null | tail -3'
    "$REPO/android/qemu/run.sh" stop >/dev/null
    after=$(sha256sum "$W/data.img" | cut -d' ' -f1)
    [ "$before" = "$after" ] && echo "the image: byte for byte as before" || echo "the image: changed (repaired or mounted)"
} 2>&1 | tee "$W/result.txt"
