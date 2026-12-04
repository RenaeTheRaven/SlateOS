#!/usr/bin/env bash
#
# Android itself on a logged data disk in the emulator (synthetic use: no
# account, no personal data): a first start, a quiet spell, two application
# installs from the repository's own APK store, a settings change -- then
# the machine is stopped without a shutdown.  $OUT/NAME/marks says at which
# log entry each step ended, for cutlog.py's cut windows; the bytes written
# per step are the write budget any storage underneath has to carry.
#
#   android-run.sh NAME [DATA_SIZE]
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
OUT="${OUT:-/mnt/development/SlateAndroid/storage-test}"
APKS="${APKS:-/mnt/development/SlateAndroid/apks}"
name="${1:?a name}"; size="${2:-1G}"
W="$OUT/$name"; mkdir -p "$W"
A1="$APKS/name.boyle.chris.sgtpuzzles/name.boyle.chris.sgtpuzzles_149.apk"
A2="$APKS/de.baumann.browser/de.baumann.browser_158.apk"
export INSTANCE="${INST:-3}" WORK="$W" AUTOSTART=1 DATALOG=1
"$REPO/android/qemu/run.sh" stop >/dev/null 2>&1 || true
rm -f "$W/data.img" "$W/base.img" "$W/marks"
truncate -s "$size" "$W/data.img"
/usr/sbin/mke2fs -q -t ext4 -F -L userdata -m 0 "$W/data.img"
cp --sparse=always "$W/data.img" "$W/base.img"
"$REPO/android/qemu/run.sh" start
q() { "$REPO/android/qemu/run.sh" ssh "$@"; }
sh_a() { q "/usr/local/bin/slate-android shell '$1'" 2>/dev/null | tr -d '\r'; }
mark() { echo "$1 $(python3 -I "$HERE/cutlog.py" count "$W/data.wlog") $(date +%T)" | tee -a "$W/marks"; }
n=0; until q true 2>/dev/null; do n=$((n + 1)); [ $n -lt 90 ] || { echo "the emulator did not answer" >&2; exit 1; }; sleep 2; done
mark linux-up
t0=$SECONDS
until [ "$(sh_a 'getprop sys.boot_completed')" = 1 ]; do
    [ $((SECONDS - t0)) -lt 1500 ] || { echo "Android did not finish booting in 25 minutes" >&2; exit 1; }
    sleep 10
done
echo "first start: $((SECONDS - t0)) s"
sleep 60; mark first-start
sleep 300; mark quiet-5min
q 'mkdir -p /android/data/local/tmp && cat > /android/data/local/tmp/a1.apk && chmod 644 /android/data/local/tmp/a1.apk' < "$A1"
q 'cat > /android/data/local/tmp/a2.apk && chmod 644 /android/data/local/tmp/a2.apk' < "$A2"
q sync; mark apks-copied
echo "install 1: $(sh_a 'pm install -r /data/local/tmp/a1.apk')"; mark install-1
sh_a 'settings put system screen_brightness 123; settings put secure slate_cut_test before-install-2'; mark settings
echo "install 2: $(sh_a 'pm install -r /data/local/tmp/a2.apk')"; mark install-2
sleep 45; mark settled
sh_a 'pm list packages' | grep -c -E 'sgtpuzzles|baumann' | sed 's/^/test packages listed by pm: /'
"$REPO/android/qemu/run.sh" stop >/dev/null          # the plug is pulled
python3 -I "$HERE/cutlog.py" info "$W/data.wlog"
