#!/usr/bin/env bash
#
# The emulator's kernel: Cascadia's patched 6.12 source (a copy of
# devices/a5/build/linux, so the iPad's build tree is left alone) with
# multi_v7_defconfig + config/android.config + android/qemu/qemu.config.
# Runs inside the cascadia-build container (android/qemu/run.sh kernel).
set -euo pipefail
ROOT=/cascadia                              # devices/a5
TREE=$ROOT/build/linux-qemu
QDIR=/android/qemu
export ARCH=arm CROSS_COMPILE=arm-linux-gnueabihf-
if [ ! -f "$TREE/Makefile" ]; then
    echo "==> copying the kernel tree (once)"
    cp -a "$ROOT/build/linux" "$TREE"
    make -C "$TREE" mrproper >/dev/null
fi
# Mainline as it was fetched, plus ashmem and nothing else: Cascadia's edits
# to existing files call into the Apple platform's code without a guard
# (p105_fb_dbg in init/main.c), and none of them matter to an emulated
# machine.  Its new files stay in the tree, unreferenced.
# ... and the Android edition's own kernel patches (0008 ashmem's glue,
# 0009 paranoid networking), which are what this kernel exists to test.
MARK=.slate-qemu-pristine-2
if [ ! -e "$TREE/$MARK" ]; then
    git -c safe.directory='*' -C "$TREE" checkout -- .
    rm -f "$TREE"/.cascadia-applied-* "$TREE"/.slate-qemu-pristine* "$TREE/include/linux/android_aid.h"
    for p in 0008-android-ashmem.patch 0009-android-paranoid-network.patch; do
        git -c safe.directory='*' -C "$TREE" apply "$ROOT/patches/tree/$p"
    done
    : > "$TREE/$MARK"
fi
# ashmem and its glue come with the copy; refresh the two files we own
cp "$ROOT/patches/files/drivers/android/ashmem.c" "$ROOT/patches/files/drivers/android/ashmem.h" "$TREE/drivers/android/"
cp "$ROOT/patches/files/include/uapi/linux/ashmem.h" "$TREE/include/uapi/linux/ashmem.h"
make -C "$TREE" multi_v7_defconfig >/dev/null
"$TREE/scripts/kconfig/merge_config.sh" -m -O "$TREE" "$TREE/.config" \
    "$ROOT/config/android.config" "$QDIR/qemu.config" >/dev/null
make -C "$TREE" olddefconfig >/dev/null
for s in ANDROID_PARANOID_NETWORK MAC80211_HWSIM ANDROID_BINDER_IPC ASHMEM SECURITY_SELINUX ARCH_VIRT VIRTIO_BLK DRM_VIRTIO_GPU PID_NS MEMCG ZRAM SQUASHFS_LZ4 FUSE_FS BLK_DEV_NBD; do
    grep -q "^CONFIG_$s=y" "$TREE/.config" || { echo "MISSING CONFIG_$s" >&2; exit 1; }
done
grep -q "^CONFIG_ARCH_APPLE_S5L=y" "$TREE/.config" && { echo "ARCH_APPLE_S5L still on" >&2; exit 1; }
make -C "$TREE" -j"${JOBS:-4}" zImage 2>&1 | tail -5
mkdir -p "$ROOT/build/qemu"
cp "$TREE/arch/arm/boot/zImage" "$ROOT/build/qemu/zImage"
ls -la "$ROOT/build/qemu/zImage"
