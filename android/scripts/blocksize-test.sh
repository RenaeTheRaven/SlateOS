#!/bin/bash
# Which SquashFS block size for the image the tablet carries?  The same
# system image at several block sizes ($STORE/blocktest/system-<N>k.sfs),
# each mounted the way the flash store is (an image FILE through slate-loop,
# direct I/O; /data in memory over the seed), but read over the cable's NFS
# instead of the flash -- so nothing has to be installed on iOS to compare.
# A proxy: the NFS link is not the flash (the script prints its speed).
#
#   blocksize-test.sh "128 64 32" [RUNS]     -> ipad-runs/<date>-blocksize/
#
# Leaves the tablet's Android stopped and its configuration as it was.
set -u
SIZES="${1:-128 64 32}"; RUNS="${2:-2}"
REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
OUT="/mnt/development/SlateAndroid/ipad-runs/$(date +%Y%m%d)-blocksize"; mkdir -p "$OUT"
SSH=(ssh -i "$HOME/.ssh/cascadia" -o ConnectTimeout=8 -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR root@10.55.0.2)
SCP=(scp -O -i "$HOME/.ssh/cascadia" -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR)
SA=/usr/local/bin/slate-android
"${SCP[@]}" "$REPO/android/scripts/appswitch.sh" root@10.55.0.2:/tmp/appswitch.sh || exit 1
"${SSH[@]}" 'cp /etc/slate-android/store.conf /tmp/store.conf.before 2>/dev/null; true'
for b in $SIZES; do
    f="$OUT/system-${b}k.txt"
    {
    echo "# system-${b}k.sfs over NFS through slate-loop, /data in memory over the seed; $(date '+%F %T')"
    "${SSH[@]}" "$SA stop >/dev/null 2>&1; mkdir -p /etc/slate-android
        printf 'STORE_KIND=nfs\nSTORE_NBD=\nSYSTEM_SRC=/mnt/store/blocktest/system-${b}k.sfs\nDATA_KIND=ram\nDATA_SEED=/mnt/store/standalone/data-seed.sfs\n' > /etc/slate-android/store.conf
        echo 3 > /proc/sys/vm/drop_caches
        (setsid nohup $SA start >/tmp/slate-android.log 2>&1 </dev/null &)
        n=0; until [ \"\$($SA shell getprop sys.boot_completed 2>/dev/null | tr -d '\r')\" = 1 ] || [ \$n -ge 240 ]; do usleep 1000000; n=\$((n+1)); done
        dmesg | grep 'slate-android: boot:' | tail -1 | sed 's/^.*slate-android: //'
        grep -h 'direct I/O\|BUFFERED' /tmp/slate-android.log | sed 's|/mnt/store/||'
        cat /sys/block/loop0/loop/dio
        cp /tmp/appswitch.sh /proc/\$(cat /run/slate-android/pid)/root/data/local/tmp/appswitch.sh
        n=0; while [ \$n -lt 30 ]; do usleep 1000000; n=\$((n+1)); done"
    r=1
    while [ $r -le "$RUNS" ]; do
        "${SSH[@]}" "set -- \$(cat /sys/block/loop0/stat); s0=\$3; $SA shell 'sh /data/local/tmp/appswitch.sh ${b}k-run$r' 2>&1 | tr -d '\r'; set -- \$(cat /sys/block/loop0/stat); echo \"${b}k-run$r: \$(( (\$3 - s0) / 2048 )) MiB read from the image file\""
        r=$((r + 1))
    done
    "${SSH[@]}" "$SA shell 'logcat -d -b crash | grep -c FATAL' | tr -d '\r' | sed 's/^/fatal exceptions in the crash log: /'"
    } 2>&1 | tee "$f"
done
"${SSH[@]}" "$SA stop >/dev/null 2>&1; rm -f /etc/slate-android/store.conf; [ -e /tmp/store.conf.before ] && mv /tmp/store.conf.before /etc/slate-android/store.conf; echo 'Android stopped; configuration as before'"
echo "results: $OUT"
