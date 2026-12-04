#!/usr/bin/env bash
# Mesa for the iPad cross-compiled on the build machine: clang and lld
# running natively (x86_64), with no ARM emulation, against a sysroot of
# Alpine 3.24's own armv7 packages.  It is the same target as mesa/build.sh's
# native build under QEMU:
#   - armv7-alpine-linux-musleabihf: EABI, hard float, VFPv3-D16, Thumb-2,
#     as Alpine's armv7 gcc defaults to;
#   - Alpine's musl, its libgcc and libstdc++, and the device's -dev
#     libraries;
#   - mesa/build.sh's meson options, word for word (read from it).
# Only the compiler differs: clang rather than gcc.  Two consequences, both
# where gcc switches on NEON for a single function, which clang cannot do on
# 32-bit ARM:
#   - the sgx driver's sgx_copy: the same NEON copy as inline assembly
#     (sgx_device.c, under __clang__);
#   - Mesa's own u_format_unpack_neon.c (a runtime-detected NEON fast path
#     for unpacking B8G8R8A8 to RGBA8): left out with -DNO_FORMAT_ASM, so that
#     one unpack is Mesa's portable C.
#
#   mesa/cross-build.sh                 build/mesa/build-cross -> build/mesa/install-cross
#   JOBS=N mesa/cross-build.sh          N compile jobs (default 4)
#   SYSROOT_ONLY=1 mesa/cross-build.sh  just the sysroot (nothing compiled)
#
# Needs docker and build/mesa/src (mesa/fetch.sh).  The sysroot is made once,
# in build/cross/armv7-sysroot: the packages unpacked with --no-scripts, so
# nothing of ARM runs.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
JOBS=${JOBS:-4}
[ -d "$ROOT/build/mesa/src" ] || { echo "no build/mesa/src: mesa/fetch.sh" >&2; exit 1; }
D=(docker); docker info >/dev/null 2>&1 || D=(sg docker -c)
run() {
    if [ "${D[0]}" = docker ]; then docker "$@"; return; fi
    local f rc=0; f=$(mktemp); printf '%q ' docker "$@" > "$f"
    sg docker -c "bash $f" || rc=$?; rm -f "$f"; return $rc
}

# mesa/build.sh's options, so the two builds cannot drift apart.  Its
# -mtls-dialect=gnu is gcc's (clang's ARM target has only the classic TLS
# dialect, the one that flag asks for), so it is left out here.
OPTS=$(sed -n '/^OPTS="/,/"$/p' "$ROOT/mesa/build.sh" | sed 's/^OPTS="//; s/"$//' |
       sed 's/-Dc_args=-mtls-dialect=gnu -Dcpp_args=-mtls-dialect=gnu//' | tr '\n' ' ')
OPTS=${OPTS//\$PREFIX//usr/local/lib/sgx-mesa}
OPTS=${OPTS//\$BT/--buildtype=release -Db_ndebug=true}
# the driver into Mesa's tree, as mesa/build.sh does (the glue patch is
# build.sh's to apply: run it once first)
( cd "$ROOT/mesa/files" && find . -type f ) | while read -r f; do
    cmp -s "$ROOT/mesa/files/$f" "$ROOT/build/mesa/src/$f" ||
        { mkdir -p "$(dirname "$ROOT/build/mesa/src/$f")"; cp "$ROOT/mesa/files/$f" "$ROOT/build/mesa/src/$f"; }
done
PKGS="musl-dev gcc g++ libdrm-dev zlib-dev linux-headers expat-dev wayland-dev wayland-protocols
libx11-dev libxext-dev libxfixes-dev libxcb-dev libxshmfence-dev libxxf86vm-dev libxrandr-dev"

run run --rm --user 0 -e SYSROOT_ONLY="${SYSROOT_ONLY:-}" -e JOBS="$JOBS" -e OPTS="$OPTS" -e PKGS="$PKGS" -e HOSTID="$(id -u):$(id -g)" \
    -v "$ROOT":/cascadia -w /cascadia alpine:3.24 sh -euc '
apk -q add alpine-keys clang lld llvm meson samurai pkgconf python3 py3-mako py3-yaml py3-packaging bison flex \
    wayland-dev >/dev/null
SYS=/cascadia/build/cross/armv7-sysroot
if [ ! -f $SYS/.ready ]; then
    rm -rf $SYS && mkdir -p $SYS
    apk -q -U --root $SYS --arch armv7 --initdb --no-scripts --keys-dir /usr/share/apk/keys/armv7 \
        --repositories-file /etc/apk/repositories add $PKGS
    touch $SYS/.ready
fi
GCCV=$(ls $SYS/usr/lib/gcc/armv7-alpine-linux-musleabihf)
if [ -n "${SYSROOT_ONLY:-}" ]; then chown -R "$HOSTID" /cascadia/build/cross; echo "sysroot ready (gcc $GCCV)"; exit 0; fi
T="--target=armv7-alpine-linux-musleabihf --sysroot=$SYS --gcc-toolchain=$SYS/usr -march=armv7-a -mfpu=vfpv3-d16 -mfloat-abi=hard -mthumb"
Q=$(printf "\047")
q() { for w in "$@"; do printf "%s%s%s, " "$Q" "$w" "$Q"; done; }
cat > /tmp/armv7.cross <<EOF
[binaries]
c = [$(q clang $T)]
cpp = [$(q clang++ $T)]
ar = ${Q}llvm-ar${Q}
strip = ${Q}llvm-strip${Q}
nm = ${Q}llvm-nm${Q}
pkg-config = ${Q}pkg-config${Q}
[built-in options]
c_args = [${Q}-DNO_FORMAT_ASM${Q}]
cpp_args = [${Q}-DNO_FORMAT_ASM${Q}]
c_link_args = [${Q}-fuse-ld=lld${Q}]
cpp_link_args = [${Q}-fuse-ld=lld${Q}]
[properties]
sys_root = ${Q}$SYS${Q}
pkg_config_libdir = ${Q}$SYS/usr/lib/pkgconfig:$SYS/usr/share/pkgconfig${Q}
[host_machine]
system = ${Q}linux${Q}
cpu_family = ${Q}arm${Q}
cpu = ${Q}armv7${Q}
endian = ${Q}little${Q}
EOF
# (no PKG_CONFIG_* here: they would reach the native lookups too -- wayland-scanner)
B=/cascadia/build/mesa
if [ ! -f $B/build-cross/build.ninja ]; then
    rm -rf $B/build-cross
    meson setup $B/build-cross $B/src --cross-file /tmp/armv7.cross $OPTS | tail -25
fi
start=$(date +%s)
ninja -C $B/build-cross -j "$JOBS"
echo "compiled in $(( $(date +%s) - start )) s with $JOBS jobs (gcc $GCCV in the sysroot)"
rm -rf $B/install-cross
DESTDIR=$B/install-cross ninja -C $B/build-cross install >/dev/null
chown -R "$HOSTID" $B/build-cross $B/install-cross /cascadia/build/cross
'
file "$ROOT"/build/mesa/install-cross/usr/local/lib/sgx-mesa/lib/libEGL.so.1.0.0 2>/dev/null || true
