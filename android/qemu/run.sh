#!/usr/bin/env bash
#
# Slate OS's Android edition on an emulated ARMv7 machine (QEMU "virt"):
# the same system.sfs and ramdisk.img, the same initramfs with stage 1,
# stage 2 and slate-android, and a kernel from the same source and
# config/android.config.  What it proves is Android's userspace on this
# kernel; what it cannot prove is anything about the iPad's own drivers
# (display, touch, Wi-Fi, audio) or its speed.
#
#   android/qemu/run.sh kernel      build the emulator's kernel (once; ~10 min)
#   android/qemu/run.sh start       build the initramfs, start QEMU (detached)
#   android/qemu/run.sh stop
#   android/qemu/run.sh ssh [CMD]   the outer Linux (dropbear, port 2222)
#   android/qemu/run.sh adb ...     adb -s 127.0.0.1:5556 ...
#   android/qemu/run.sh shot FILE   the screen as a PNG (QEMU's own view of it)
#   android/qemu/run.sh console     the kernel's serial console so far
#
# MEM= guest RAM in MB (default 512, with mem=468M: what the iPad's kernel
# sees).  AUTOSTART=0 leaves Android to `slate-android start` over ssh.
# INSTANCE=1 (2, ...) is a second machine beside the first: its own data
# image and work directory, ssh on 2222+N, adb on 5556+2N.
# STORECONF=store-net.conf: the store as on the iPad -- NFS and network
# block devices from a server on this computer (see that file) -- instead
# of the three virtio disks: a rehearsal of the iPad's boot path.
# NET=wifi arranges the network as on the iPad: the wired link is the outer
# Linux's alone (ssh and adb; renamed lan0, which Android's Ethernet service
# does not look at), and Android's only network is Wi-Fi -- the simulated
# radio wlan0, against android/qemu/wifi-ap.sh.
# DATA_SIZE=256M the size of a data image made here (default 3G).
# DATALOG=1 logs every write and flush the guest sends to the data disk into
# $WORK/data.wlog (QEMU's blklogwrites; dm-log-writes format), for
# android/storage/cutlog.py: the disk as it would be after a power cut.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"            # android/qemu
REPO="$(cd "$HERE/../.." && pwd)"
A5="$REPO/devices/a5"
STORE="${STORE:-/mnt/development/SlateAndroid/store}"
INSTANCE="${INSTANCE:-0}"
if [ "$INSTANCE" = 0 ]; then
    WORK="${WORK:-/mnt/development/SlateAndroid/qemu}"; NAME=slate-qemu
else
    WORK="${WORK:-/mnt/development/SlateAndroid/qemu-$INSTANCE}"; NAME=slate-qemu-$INSTANCE
fi
MEM="${MEM:-512}"; KMEM="${KMEM:-468M}"
SSHP=$((2222 + INSTANCE)); ADBP=$((5556 + 2 * INSTANCE))
NET="${NET:-wired}"
STORECONF="${STORECONF:-store.conf}"
dock() {
    if docker info >/dev/null 2>&1; then docker "$@"
    else sg docker -c "docker $(printf '%q ' "$@")"; fi
}
fail() { printf 'error: %s\n' "$*" >&2; exit 1; }

cmd_kernel() {
    dock run --rm --user "$(id -u):$(id -g)" -v "$A5":/cascadia -v "$REPO/android":/android \
        -w /cascadia cascadia-build:latest bash /android/qemu/build-kernel.sh
}

cmd_start() {
    [ -s "$A5/build/qemu/zImage" ] || fail "no emulator kernel -- $0 kernel"
    [ -s "$STORE/system.sfs" ] && [ -s "$STORE/ramdisk.img" ] || fail "no system.sfs / ramdisk.img in $STORE -- android/scripts/store.sh images"
    [ -d "$A5/build/overlay" ] || fail "no build/overlay -- CASCADIA_EDITION=android ./cascadia k93 build"
    mkdir -p "$WORK"
    if [ ! -e "$WORK/data.img" ]; then
        truncate -s "${DATA_SIZE:-3G}" "$WORK/data.img"
        dock run --rm --user "$(id -u):$(id -g)" -v "$WORK":/work slate-android-build:latest \
            mke2fs -q -t ext4 -F -L userdata -m 0 /work/data.img
    fi
    dock rm -f $NAME >/dev/null 2>&1 || true
    # a disk is whole sectors: the ramdisk's gzip is padded, not cut
    cp "$STORE/ramdisk.img" "$WORK/ramdisk.blk"
    truncate -s %512 "$WORK/ramdisk.blk"
    : > "$WORK/console.log"
    local auto=${AUTOSTART:-1}
    local datadrive="-drive if=none,id=data,file=/work/data.img,format=raw"
    if [ -n "${DATALOG:-}" ]; then
        rm -f "$WORK/data.wlog"; truncate -s 16G "$WORK/data.wlog"      # sparse; the log grows into it
        datadrive="-blockdev driver=file,filename=/work/data.img,node-name=dfile -blockdev driver=file,filename=/work/data.wlog,node-name=dlog -blockdev driver=blklogwrites,file=dfile,log=dlog,node-name=data"
    fi
    # the guest's command line is a file: `sg docker -c` goes through sh,
    # and no quoting of a multi-line script survives both shells
    cat > "$WORK/boot.sh" <<BOOT
set -e
rm -rf /tmp/r; mkdir /tmp/r
cp -a /a5/build/initramfs-root/. /tmp/r/
cp -a /a5/build/overlay/. /tmp/r/
mkdir -p /tmp/r/etc/slate-android /tmp/r/usr/local/bin
cp /android/target/slate-android /tmp/r/usr/local/bin/slate-android
cp /android/target/slate-cloud /tmp/r/usr/local/bin/slate-cloud; chmod 755 /tmp/r/usr/local/bin/slate-cloud
printf 'CLOUD_HOST=10.0.2.2\nCLOUD_PORT=12050\n' > /tmp/r/etc/slate-android/cloud.conf
cp /android/qemu/$STORECONF /tmp/r/etc/slate-android/store.conf
if [ "$auto" = 1 ]; then rm -f /tmp/r/etc/slate-android/autostart-off
else : > /tmp/r/etc/slate-android/autostart-off; fi
chmod 700 /tmp/r/root /tmp/r/root/.ssh /tmp/r/etc/dropbear 2>/dev/null || true
chmod 600 /tmp/r/root/.ssh/authorized_keys /tmp/r/etc/dropbear/* 2>/dev/null || true
( cd /tmp/r && find . | cpio -o -H newc -R 0:0 2>/dev/null | gzip -1 ) > /work/initramfs.cpio.gz
exec qemu-system-arm -M virt,highmem=off -cpu cortex-a15 -smp 2 -m $MEM -global virtio-mmio.force-legacy=false \\
    -kernel /a5/build/qemu/zImage -initrd /work/initramfs.cpio.gz \\
    -append "console=ttyAMA0 loglevel=6 mem=$KMEM ip=10.0.2.15::10.0.2.2:255.255.255.0:slate:eth0:off androidboot.hardware=k93 androidboot.selinux=permissive slate.edition=android loop.max_part=7 slate.net=$NET panic=10" \\
    -drive if=none,id=sys,file=/store/system.sfs,format=raw,readonly=on -device virtio-blk-device,drive=sys \\
    $datadrive -device virtio-blk-device,drive=data \\
    -drive if=none,id=rd,file=/work/ramdisk.blk,format=raw,readonly=on -device virtio-blk-device,drive=rd \\
    -device virtio-gpu-device,xres=1024,yres=768 \\
    -device virtio-multitouch-device \\
    -netdev user,id=n0,hostfwd=tcp:127.0.0.1:$SSHP-:22,hostfwd=tcp:127.0.0.1:$ADBP-:5555 \\
    -device virtio-net-device,netdev=n0 \\
    -display none -serial file:/work/console.log \\
    -monitor unix:/work/mon.sock,server,nowait
BOOT
    dock run -d --name $NAME --network host \
        -v "$A5":/a5:ro -v "$REPO/android":/android:ro -v "$STORE":/store:ro -v "$WORK":/work \
        slate-qemu:latest sh /work/boot.sh >/dev/null
    echo "started: console $WORK/console.log, ssh port $SSHP, adb port $ADBP"
}

cmd_ssh() {
    ssh -i "$HOME/.ssh/cascadia" -o BatchMode=yes -o StrictHostKeyChecking=no \
        -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR -o ConnectTimeout=10 -p $SSHP root@127.0.0.1 "$@"
}

cmd_shot() {
    local out="${1:?a file to write}"
    printf '%s\n' 'rm -f /work/shot.ppm; echo "screendump /work/shot.ppm" | socat - UNIX-CONNECT:/work/mon.sock >/dev/null; sleep 1' > "$WORK/shot.sh"
    dock exec $NAME sh /work/shot.sh
    python3 "$REPO/ui/scripts/fb2png.py" "$WORK/shot.ppm" "$out" 2>/dev/null \
        || python3 - "$WORK/shot.ppm" "$out" <<'PY'
import sys, zlib, struct
d = open(sys.argv[1], 'rb').read()
assert d[:2] == b'P6'
parts = d.split(None, 4); w, h = int(parts[1]), int(parts[2]); px = parts[4]
raw = b''.join(b'\0' + px[y*w*3:(y+1)*w*3] for y in range(h))
def ch(t, b): return struct.pack('>I', len(b)) + t + b + struct.pack('>I', zlib.crc32(t + b))
open(sys.argv[2], 'wb').write(b'\x89PNG\r\n\x1a\n' + ch(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)) + ch(b'IDAT', zlib.compress(raw, 6)) + ch(b'IEND', b''))
PY
    echo "$out"
}

case "${1:-}" in
    kernel)  cmd_kernel ;;
    start)   cmd_start ;;
    stop)    dock rm -f $NAME ;;
    ssh)     shift; cmd_ssh "$@" ;;
    adb)     shift; adb connect 127.0.0.1:$ADBP >/dev/null 2>&1 || true; adb -s 127.0.0.1:$ADBP "$@" ;;
    shot)    shift; cmd_shot "$@" ;;
    console) cat "$WORK/console.log" ;;
    *) sed -n '2,22p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'; exit 1 ;;
esac
