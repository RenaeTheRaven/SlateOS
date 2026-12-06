#!/usr/bin/env bash
#
# Mesa with the port's SGX543 driver (devices/a5/mesa), built for Android:
# libEGL_mesa.so, libGLESv1_CM_mesa.so, libGLESv2_mesa.so and Mesa's own
# libraries, for /vendor/lib/egl and /vendor/lib.
#
#   android/gpu/build.sh            fetch what is missing, build, collect
#   android/gpu/build.sh --clean    the same from an empty build directory
#
# What it uses, none of it in git:
#   $OUT/ndk/android-ndk-r27c       Google's NDK (clang 18; Mesa 26 does not
#                                   build with AOSP 8.1's clang 5)
#   $OUT/mesa/src                   Mesa at the release the driver is written
#                                   against, the driver and the patches in it
#   $OUT/mesa/build, $OUT/mesa/out  the build, and the libraries to install
#
# The tree is put together the same way every time: Mesa at the pinned
# commit, devices/a5/mesa/mesa.patch (the lines that register the driver),
# devices/a5/mesa/files (the driver), then android/gpu/patches/*.patch in
# order (what Android needs: see each patch's head).
#
# SLATE_GPU_EXPERIMENTAL=1: a patch in android/gpu/experimental takes the
# place of the one in patches/ with the same number (see its README).
#
# Environment: OUT (default /mnt/development/SlateAndroid), JOBS,
# MESA_SEED (a local clone of Mesa to take the source from instead of the
# network: the Linux edition's devices/a5/build/mesa/src will do),
# MESA_URL, NDK_URL.
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
PORT="$REPO/devices/a5/mesa"
OUT="${OUT:-/mnt/development/SlateAndroid}"
JOBS="${JOBS:-$(nproc)}"
NDK_VER=android-ndk-r27c
NDK_SHA1=090e8083a715fdb1a3e402d0763c388abb03fb4e
NDK_URL="${NDK_URL:-https://dl.google.com/android/repository/$NDK_VER-linux.zip}"
API=27
COMMIT=$(sed -n 's/^COMMIT=\([0-9a-f]*\).*/\1/p' "$PORT/fetch.sh")
TAG=$(sed -n 's/^TAG=\(.*\)/\1/p' "$PORT/fetch.sh")
SRC="$OUT/mesa/src"; BD="$OUT/mesa/build"; RES="$OUT/mesa/out"

say() { printf '==> %s\n' "$*"; }
fail() { echo "error: $*" >&2; exit 1; }
g() { git -c safe.directory="$SRC" -C "$SRC" "$@"; }
D=(docker); docker info >/dev/null 2>&1 || D=(sg docker -c)
dock() {
    if [ "${D[0]}" = docker ]; then docker "$@"; return; fi
    local f rc=0; f=$(mktemp); printf '%q ' docker "$@" > "$f"
    sg docker -c "bash $f" || rc=$?; rm -f "$f"; return $rc
}

[ "${1:-}" = --clean ] && rm -rf "$BD"

# ---- the NDK -------------------------------------------------------------
if [ ! -x "$OUT/ndk/$NDK_VER/toolchains/llvm/prebuilt/linux-x86_64/bin/armv7a-linux-androideabi$API-clang" ]; then
    say "the NDK ($NDK_VER, about 640 MB)"
    mkdir -p "$OUT/ndk"
    curl -fL -A curl -o "$OUT/ndk/ndk.zip" "$NDK_URL"
    echo "$NDK_SHA1  $OUT/ndk/ndk.zip" | sha1sum -c - >/dev/null || fail "the NDK's checksum is wrong"
    ( cd "$OUT/ndk" && unzip -q ndk.zip && rm ndk.zip )
fi

# ---- Mesa's source at the pin ---------------------------------------------
if [ "$(g rev-parse -q --verify HEAD 2>/dev/null || true)" != "$COMMIT" ]; then
    mkdir -p "$OUT/mesa"; rm -rf "$SRC"
    if [ -n "${MESA_SEED:-}" ]; then
        say "Mesa $TAG from $MESA_SEED"
        git -c advice.detachedHead=false clone -q --no-hardlinks "file://$MESA_SEED" "$SRC"
    else
        for url in ${MESA_URL:-https://gitlab.freedesktop.org/mesa/mesa.git https://github.com/chaotic-cx/mesa-mirror.git}; do
            say "Mesa $TAG from ${url#https://}"
            rm -rf "$SRC"
            git -c advice.detachedHead=false clone -q --depth 1 --branch "$TAG" "$url" "$SRC" && break
        done
    fi
    g -c advice.detachedHead=false checkout -q "$COMMIT" 2>/dev/null || true
    [ "$(g rev-parse HEAD)" = "$COMMIT" ] || fail "Mesa is not at $COMMIT"
fi

# ---- the driver and the patches into it ------------------------------------
# One stamp over everything that goes in: when it changes the tree is taken
# back to the pin and put together again (ninja then rebuilds what differs).
patches=()
for p in "$HERE"/patches/*.patch; do
    [ -e "$p" ] || continue
    n=$(basename "$p"); n=${n%%-*}
    if [ "${SLATE_GPU_EXPERIMENTAL:-0}" = 1 ]; then
        for x in "$HERE"/experimental/"$n"-*.patch; do [ -e "$x" ] && p=$x; done
    fi
    patches+=("$p")
done
stamp=$( { cat "$PORT/mesa.patch" "${patches[@]}" 2>/dev/null; ( cd "$PORT/files" && find . -type f | sort | xargs cat ); } | sha256sum | cut -d' ' -f1)
if [ "$(cat "$SRC/.slate-stamp" 2>/dev/null || true)" != "$stamp" ]; then
    say "the driver and the patches into Mesa's tree"
    # keep the files' times where their content does not change
    tmp=$(mktemp -d)
    ( cd "$SRC" && { g diff --name-only; g ls-files --others --exclude-standard; } | { grep -v '^\.slate-stamp$\|^subprojects/' || true; } | while read -r f; do
          mkdir -p "$tmp/$(dirname "$f")"; cp -p "$f" "$tmp/$f"; done )
    g checkout -q -- .
    g clean -qfd -e .slate-stamp -e subprojects/packagecache -e 'subprojects/libdrm-*'
    ( cd "$PORT/files" && find . -type f ) | while read -r f; do
        mkdir -p "$(dirname "$SRC/$f")"; cp "$PORT/files/$f" "$SRC/$f"
    done
    g apply "$PORT/mesa.patch"
    for p in "${patches[@]}"; do
        g apply "$p" || fail "$(basename "$p") does not apply"
        printf '    %s\n' "${p#"$HERE"/}"
    done
    ( cd "$tmp" && find . -type f ) | while read -r f; do
        [ -f "$SRC/$f" ] && cmp -s "$tmp/$f" "$SRC/$f" && touch -r "$tmp/$f" "$SRC/$f"
    done
    rm -rf "$tmp"
    echo "$stamp" > "$SRC/.slate-stamp"
fi

# ---- build ------------------------------------------------------------------
dock image inspect slate-mesa-android >/dev/null 2>&1 || { say "the build image"; dock build -q -t slate-mesa-android "$HERE" >/dev/null; }

OPTS="--buildtype=release -Db_ndebug=true --prefix=/vendor --libdir=lib
    -Dplatforms=android -Dplatform-sdk-version=$API -Dandroid-stub=true -Dandroid-libbacktrace=disabled
    -Dgallium-drivers=sgx -Dvulkan-drivers= -Degl=enabled -Dgbm=disabled -Dglx=disabled
    -Dgles1=enabled -Dgles2=enabled -Degl-lib-suffix=_mesa -Dgles-lib-suffix=_mesa -Dopengl=true -Dglvnd=disabled -Dllvm=disabled
    -Dvalgrind=disabled -Dlibunwind=disabled -Dzstd=disabled -Dxmlconfig=disabled -Dexpat=disabled
    -Dshader-cache=disabled -Dtools= -Dbuild-tests=false -Dgallium-va=disabled
    -Dgallium-rusticl=false -Dvideo-codecs= -Dteflon=false -Dlmsensors=disabled
    -Dmicrosoft-clc=disabled -Dspirv-tools=disabled -Dallow-fallback-for=libdrm
    -Dlibdrm:default_library=static -Dlibdrm:intel=disabled -Dlibdrm:radeon=disabled
    -Dlibdrm:amdgpu=disabled -Dlibdrm:nouveau=disabled -Dlibdrm:vmwgfx=disabled
    -Dlibdrm:freedreno=disabled -Dlibdrm:vc4=disabled -Dlibdrm:etnaviv=disabled
    -Dlibdrm:cairo-tests=disabled -Dlibdrm:man-pages=disabled -Dlibdrm:valgrind=disabled
    -Dlibdrm:tests=false"

say "building for armeabi-v7a, API $API ($JOBS jobs)"
mkdir -p "$BD" "$RES"
dock run --rm --user 0 -e JOBS="$JOBS" -e OPTS="$OPTS" -e API="$API" -e HOSTID="$(id -u):$(id -g)" \
    -v "$OUT/ndk/$NDK_VER":/ndk:ro -v "$SRC":/src -v "$BD":/build -v "$RES":/out \
    -v "$REPO/android/gpu":/gpu:ro -v "$REPO/devices/a5/tools/sgx/gl":/gltests:ro \
    slate-mesa-android bash -euc '
T=/ndk/toolchains/llvm/prebuilt/linux-x86_64/bin
cat > /tmp/android-armv7.cross <<X
[binaries]
ar = "$T/llvm-ar"
c = "$T/armv7a-linux-androideabi$API-clang"
cpp = ["$T/armv7a-linux-androideabi$API-clang++", "-fno-exceptions", "-fno-unwind-tables", "-fno-asynchronous-unwind-tables", "--start-no-unused-arguments", "-static-libstdc++", "--end-no-unused-arguments"]
c_ld = "lld"
cpp_ld = "lld"
strip = "$T/llvm-strip"
nm = "$T/llvm-nm"
pkg-config = ["env", "PKG_CONFIG_LIBDIR=/nonexistent", "pkg-config"]
[built-in options]
c_args = ["-DNO_FORMAT_ASM", "-mcpu=cortex-a9", "-mfpu=neon"]
cpp_args = ["-DNO_FORMAT_ASM", "-mcpu=cortex-a9", "-mfpu=neon"]
[host_machine]
system = "android"
cpu_family = "arm"
cpu = "armv7"
endian = "little"
X
sed -i "s/\"/\x27/g" /tmp/android-armv7.cross
git config --global --add safe.directory "*"
mkdir -p /build/cross && cp /tmp/android-armv7.cross /build/cross/new
WANT="$OPTS $(sha256sum < /build/cross/new)"
if [ ! -f /build/build.ninja ]; then
    cp /build/cross/new /build/cross/android-armv7.cross
    meson setup /build /src --cross-file /build/cross/android-armv7.cross $OPTS > /build/meson-setup.log 2>&1 || { tail -40 /build/meson-setup.log; exit 1; }
elif [ "$(cat /build/.slate-options 2>/dev/null)" != "$WANT" ]; then
    cp /build/cross/new /build/cross/android-armv7.cross
    meson setup --reconfigure /build /src --cross-file /build/cross/android-armv7.cross $OPTS > /build/meson-setup.log 2>&1 || { tail -40 /build/meson-setup.log; exit 1; }
fi
printf "%s" "$WANT" > /build/.slate-options
start=$(date +%s)
ninja -C /build -j "$JOBS" > /build/ninja.log 2>&1 || { grep -B2 -A12 "error:\|FAILED" /build/ninja.log | head -80; exit 1; }
echo "    compiled in $(( $(date +%s) - start )) s"
rm -rf /build/install /out/vendor
DESTDIR=/build/install ninja -C /build install > /dev/null
mkdir -p /out/vendor/lib/egl /out/vendor/bin
I=/build/install/vendor/lib
cp $I/libEGL_mesa.so $I/libGLESv1_CM_mesa.so $I/libGLESv2_mesa.so /out/vendor/lib/egl/
for f in $I/libgallium*.so $I/libglapi*.so; do [ -e "$f" ] && cp "$f" /out/vendor/lib/; done
$T/llvm-strip --strip-unneeded /out/vendor/lib/*.so /out/vendor/lib/egl/*.so
# the driver tests of the port that need nothing but EGL (surfaceless) and
# GLES 2: each draws on the GPU into a render target, reads it back and
# checks the pixels.  For adb shell; they are not part of the image.
CC="$T/armv7a-linux-androideabi$API-clang -O2 -mcpu=cortex-a9 -mfpu=neon"
for t in glclear gltri glfs gltex glblend gldepth glstencil glspeed glcull glvtx glmip; do
    $CC -I/src/include /gltests/$t.c -L/out/vendor/lib/egl -l:libEGL_mesa.so -l:libGLESv2_mesa.so -lm \
        -o /out/vendor/bin/$t 2>/build/test-$t.log || echo "    (test $t did not build: build/test-$t.log)"
done
# and the tests of this edition (android/gpu/tests)
for f in /gpu/tests/*.c; do
    [ -f "$f" ] || continue
    t=$(basename "$f" .c)
    $CC -I/src/include "$f" -L/out/vendor/lib/egl -l:libEGL_mesa.so -l:libGLESv2_mesa.so -lm \
        -o /out/vendor/bin/$t 2>/build/test-$t.log || echo "    (test $t did not build: build/test-$t.log)"
done
chown -R "$HOSTID" /build /out
'
# the notice that has to travel with these libraries (see notice.sh)
OUT="$OUT" "$HERE/notice.sh"
say "in $RES/vendor:"
( cd "$RES/vendor" && find . -type f -printf '    %-44p %10s bytes\n' | sort )
