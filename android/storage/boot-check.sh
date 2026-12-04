#!/usr/bin/env bash
#
# Does Android itself come back after a cut?  For each log ENTRY: the disk
# as it was at that moment of android-run.sh's log (cutlog.py image), the
# emulator started on it, and what Android says once it has booted.
#
#   boot-check.sh NAME ENTRY...
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
OUT="${OUT:-/mnt/development/SlateAndroid/storage-test}"
name="${1:?the name of an android-run}"; shift
SRC="$OUT/$name"
for k in "$@"; do
    W="$OUT/$name-boot-$k"; mkdir -p "$W"
    export INSTANCE="${INST:-3}" WORK="$W" AUTOSTART=1
    unset DATALOG
    "$REPO/android/qemu/run.sh" stop >/dev/null 2>&1 || true
    python3 -I "$HERE/cutlog.py" image "$SRC/base.img" "$SRC/data.wlog" "$k" "$W/data.img" >/dev/null
    "$REPO/android/qemu/run.sh" start >/dev/null
    q() { "$REPO/android/qemu/run.sh" ssh "$@"; }
    sh_a() { q "/usr/local/bin/slate-android shell '$1'" 2>/dev/null | tr -d '\r'; }
    n=0; until q true 2>/dev/null; do n=$((n + 1)); [ $n -lt 90 ] || break; sleep 2; done
    t0=$SECONDS; ok=no
    while [ $((SECONDS - t0)) -lt 1500 ]; do
        [ "$(sh_a 'getprop sys.boot_completed')" = 1 ] && { ok=yes; break; }
        sleep 10
    done
    {
        echo "== cut after entry $k: booted $ok in $((SECONDS - t0)) s"
        q 'cat /run/slate-android/data-fsck.log 2>/dev/null | tail -2; dmesg | grep -E "EXT4-fs.*(recover|error|orphan)" | cut -c1-110 | tail -3'
        echo "  puzzles: $(sh_a 'pm path name.boyle.chris.sgtpuzzles' | head -1)"
        echo "  browser: $(sh_a 'pm path de.baumann.browser' | head -1)"
        echo "  brightness setting: $(sh_a 'settings get system screen_brightness')   marker: $(sh_a 'settings get secure slate_cut_test')"
        echo "  fatal exceptions: $(sh_a 'logcat -d -b crash' | grep -c 'FATAL EXCEPTION')   system_server starts: $(sh_a 'logcat -d -b events' | grep -c 'boot_progress_system_run')"
    } 2>&1 | tee "$W/result.txt"
    "$REPO/android/qemu/run.sh" stop >/dev/null
    rm -f "$W/data.img"
done
