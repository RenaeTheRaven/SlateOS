#!/bin/sh
# Runs in the emulator's outer Linux: the synthetic workload on a container
# that lives in listed ranges of a larger volume (range-test.sh).
#   guest-range.sh "MOUNT OPTIONS" OPS_IN_SESSION_1 [early-clean]
# Two sessions.  Each sets the marker to dirty (and flushes it) before the
# file system is mounted.  The first ends properly: unmount, then the marker
# to clean, flushed.  The second is left running for the plug to be pulled.
# early-clean is the control: the marker is set to clean while the file
# system is still mounted and busy, which is the mistake the check exists to
# catch.
OPTS="$1"; N1="$2"; CTL="${3:-}"
for d in /dev/vda /dev/vdb /dev/vdc; do
    [ -b "$d" ] || continue
    m=$(dd if="$d" bs=4 count=1 2>/dev/null | od -An -tx1 | tr -d ' \n')
    case "$m" in 68737173|1f8b*) ;; *) VOL=$d ;; esac
done
[ -n "$VOL" ] || { echo "no volume disk"; exit 1; }
[ -e /dev/mapper/control ] || { mkdir -p /dev/mapper; mknod /dev/mapper/control c 10 236; }
sed "s#VOLUME#$VOL#" /tmp/hdr.table > /tmp/hdr.t
sed "s#VOLUME#$VOL#" /tmp/data.table > /tmp/data.t
HDR=/dev/$(/tmp/dmrange slate-hdr /tmp/hdr.t | cut -d' ' -f1) || exit 1
DATA=/dev/$(/tmp/dmrange slate-data /tmp/data.t | cut -d' ' -f1) || exit 1
echo "volume $VOL, header $HDR, data $DATA ($(cat /sys/block/${DATA#/dev/}/size) sectors)"
mark() { printf 'SLATE-CONTAINER v1 state=%s session=%s\n' "$1" "$2" | dd of=$HDR bs=512 count=1 conv=sync,fsync 2>/dev/null; }
T=/mnt/t/t
session() {     # NUMBER FIRST LAST
    mark dirty $1
    mkdir -p /mnt/t
    mount -t ext4 -o "$OPTS" $DATA /mnt/t || { echo "mount failed"; exit 1; }
    mkdir -p $T/f
    [ -e $T/manifest ] || { : > $T/manifest; fsync $T/manifest; fsync $T; fsync /mnt/t; }
    n=0
    while read op i v; do
        n=$((n + 1))
        [ $n -ge $2 ] || continue
        [ $n -le $3 ] || break
        [ "$CTL" = early-clean ] && [ $1 = 1 ] && [ $n = $(($3 - 40)) ] && { mark clean 1; echo "control: marker set to clean 40 operations early"; }
        case "$op" in
            W) dd if=/tmp/gen/src/$i.$v of=$T/f/$i.tmp bs=64k conv=fsync 2>/dev/null
               mv $T/f/$i.tmp $T/f/$i; fsync $T/f ;;
            D) rm -f $T/f/$i; fsync $T/f ;;
        esac
        echo "$op $i $v" >> $T/manifest; fsync $T/manifest
    done < /tmp/gen/ops
    echo "session $1: operations $2 to $3 done"
}
TOTAL=$(wc -l < /tmp/gen/ops)
session 1 1 "$N1"
umount /mnt/t
[ "$CTL" = early-clean ] || mark clean 1
echo "session 1 closed: marker clean"
session 2 $((N1 + 1)) "$TOTAL"
echo "session 2 left open: $(wc -l < $T/manifest) manifest lines"
