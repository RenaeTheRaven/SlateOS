#!/bin/sh
# Runs in the emulator's outer Linux (busybox): the synthetic workload of
# cutlog.py on the data disk.  guest-workload.sh "MOUNT OPTIONS" [nosync]
# Every operation is made durable before its line goes into the manifest.
OPTS="$1"; MODE="${2:-sync}"
for d in /dev/vda /dev/vdb /dev/vdc; do
    [ -b "$d" ] || continue
    m=$(dd if="$d" bs=4 count=1 2>/dev/null | od -An -tx1 | tr -d ' \n')
    case "$m" in 68737173|1f8b*) ;; *) DEV=$d ;; esac
done
[ -n "$DEV" ] || { echo "no data disk"; exit 1; }
mkdir -p /mnt/t
mount -t ext4 -o "$OPTS" "$DEV" /mnt/t || { echo "mount failed"; exit 1; }
grep " /mnt/t " /proc/mounts
T=/mnt/t/t
mkdir -p $T/f
: > $T/manifest
s() { [ "$MODE" = nosync ] || fsync "$@"; }
s $T/manifest; s $T; s /mnt/t
n=0
while read op i v; do
    case "$op" in
        W) if [ "$MODE" = nosync ]; then dd if=/tmp/gen/src/$i.$v of=$T/f/$i.tmp bs=64k 2>/dev/null
           else dd if=/tmp/gen/src/$i.$v of=$T/f/$i.tmp bs=64k conv=fsync 2>/dev/null; fi
           mv $T/f/$i.tmp $T/f/$i; s $T/f ;;
        D) rm -f $T/f/$i; s $T/f ;;
    esac
    echo "$op $i $v" >> $T/manifest; s $T/manifest
    n=$((n + 1))
done < /tmp/gen/ops
echo "workload done: $n operations"
