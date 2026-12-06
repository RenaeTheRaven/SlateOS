#!/bin/sh
# Slate OS, Android edition: the notice that has to travel with Mesa's
# libraries.  AOSP collects notices for what AOSP builds; Mesa is built
# outside it (android/gpu/build.sh) and copied into /vendor, so the image's
# own NOTICE.html.gz says nothing about it.  This writes
# $RES/vendor/etc/NOTICE.mesa.txt from the sources that were built; device.mk
# installs it as /vendor/etc/NOTICE.mesa.txt.
#
#   android/gpu/notice.sh            (after android/gpu/build.sh; also run by it)
#
# Environment: OUT (default /mnt/development/SlateAndroid).
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
PORT="$HERE/../../devices/a5/mesa"
OUT="${OUT:-/mnt/development/SlateAndroid}"
SRC="$OUT/mesa/src"; RES="$OUT/mesa/out"
[ -f "$SRC/docs/license.rst" ] || { echo "notice.sh: no Mesa source in $SRC" >&2; exit 1; }
COMMIT=$(sed -n 's/^COMMIT=\([0-9a-f]*\).*/\1/p' "$PORT/fetch.sh" 2>/dev/null || true)
TAG=$(sed -n 's/^TAG=\(.*\)/\1/p' "$PORT/fetch.sh" 2>/dev/null || true)
DRM=$(ls -d "$SRC"/subprojects/libdrm-* 2>/dev/null | head -1)
N="$RES/vendor/etc/NOTICE.mesa.txt"
mkdir -p "$(dirname "$N")"
rule() { printf '\n%s\n%s\n%s\n\n' "========================================================================" "$1" "========================================================================"; }
{
    echo "Notices for the libraries in /vendor/lib that are built from Mesa:"
    echo "libgallium_dri.so, egl/libEGL_mesa.so, egl/libGLESv1_CM_mesa.so,"
    echo "egl/libGLESv2_mesa.so."
    echo
    echo "Mesa ${TAG:-(release not recorded)}${COMMIT:+, commit $COMMIT}, https://www.mesa3d.org/"
    echo "with the driver for the PowerVR SGX543MP2 from Project Cascadia (MIT, as"
    echo "Mesa's) and the patches in android/gpu/patches of Slate OS (MIT)."
    [ -n "$DRM" ] && echo "$(basename "$DRM") is built into the library (MIT; its notice is below)."
    echo "The C++ run time (LLVM libc++ from the Android NDK) is linked in"
    echo "statically: Apache License 2.0 with LLVM Exceptions; both texts are"
    echo "below."
    echo
    echo "Mesa's source files carry their own copyright lines; the complete"
    echo "source is the release named above plus the files and patches in the"
    echo "Slate OS repository.  Files in Mesa's tree under other terms than the"
    echo "ones reproduced here belong to drivers that are not built for this"
    echo "image, or are kernel interface headers used under their system-call"
    echo "note."
    rule "Mesa: docs/license.rst"
    cat "$SRC/docs/license.rst"
    for l in MIT BSL-1.0 SGI-B-2.0 Apache-2.0; do
        [ -f "$SRC/licenses/$l" ] || continue
        rule "Mesa: licenses/$l"
        cat "$SRC/licenses/$l"
    done
    NT=$(ls "$OUT"/ndk/android-ndk-*/NOTICE.toolchain 2>/dev/null | head -1)
    if [ -n "$NT" ] && grep -q 'LLVM Exceptions to the Apache 2.0 License' "$NT"; then
        rule "LLVM libc++: the LLVM Exceptions to the Apache 2.0 License"
        awk '/LLVM Exceptions to the Apache 2.0 License/{f=1} f&&/^=====/{exit} f{print}' "$NT"
    fi
    if [ -n "$DRM" ] && [ -f "$DRM/xf86drm.c" ]; then
        rule "$(basename "$DRM"): the notice of xf86drm.c (other files carry notices of the same form)"
        awk '/^\/\*$/{f=1} f{print} f&&/^ \*\/$/{exit}' "$DRM/xf86drm.c"
    fi
} > "$N"
echo "    $N ($(wc -c < "$N") bytes)"
