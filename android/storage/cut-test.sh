#!/usr/bin/env bash
#
# One power-cut experiment on a simulated data disk (android/storage/README.md).
#
#   cut-test.sh synth NAME "MOUNT OPTIONS" [nosync] [CUTS]
#
# Makes a fresh 256 MiB ext4 image as the launcher's would be, starts the
# emulator's Linux (no Android) with the disk's writes logged, runs the
# synthetic workload on it, stops the machine without unmounting, and checks
# CUTS power cuts under both models.  Results: $OUT/NAME/.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
OUT="${OUT:-/mnt/development/SlateAndroid/storage-test}"
INST="${INST:-3}"
kind="${1:?synth}"; name="${2:?a name}"; opts="${3:?mount options}"; mode="${4:-sync}"; cuts="${5:-300}"
[ "$kind" = synth ] || { echo "only synth so far" >&2; exit 2; }
W="$OUT/$name"
mkdir -p "$W"
GEN="$OUT/gen"
[ -s "$GEN/ops" ] || python3 -I "$HERE/cutlog.py" gen "$GEN"
export INSTANCE=$INST WORK="$W" AUTOSTART=0 DATALOG=1 DATA_SIZE=256M
"$REPO/android/qemu/run.sh" stop >/dev/null 2>&1 || true
rm -f "$W/data.img" "$W/base.img"
truncate -s 256M "$W/data.img"
/usr/sbin/mke2fs -q -t ext4 -F -L userdata -m 0 "$W/data.img"
cp --sparse=always "$W/data.img" "$W/base.img"
"$REPO/android/qemu/run.sh" start
q() { "$REPO/android/qemu/run.sh" ssh "$@"; }
n=0; until q true 2>/dev/null; do n=$((n + 1)); [ $n -lt 90 ] || { echo "the emulator did not answer" >&2; exit 1; }; sleep 2; done
tar -C "$OUT" -cf - gen | q 'mkdir -p /tmp && tar -C /tmp -xf -'
q 'cat > /tmp/guest-workload.sh' < "$HERE/guest-workload.sh"
q "sh /tmp/guest-workload.sh '$opts' $mode" | tee "$W/workload.txt"
"$REPO/android/qemu/run.sh" stop >/dev/null          # the plug is pulled: nothing was unmounted
{
    echo "== $name: ext4, mount options '$opts', workload $mode"
    python3 -I "$HERE/cutlog.py" info "$W/data.wlog"
    for model in ordered volatile; do
        python3 -I "$HERE/cutlog.py" check "$W/base.img" "$W/data.wlog" --gen "$GEN" --model $model --cuts "$cuts" --keep-failures "$W/failures-$model" || true
    done
} 2>&1 | tee "$W/result.txt"
