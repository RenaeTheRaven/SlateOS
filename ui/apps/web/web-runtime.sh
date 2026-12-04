#!/usr/bin/env bash
# Slate OS's web runtime, on the build machine (docs/WEB.md): WebKitGTK 4.1,
# Xorg (fbdev, evdev), GStreamer and svkbd from ARMv7 Alpine, with slate-web,
# cut to what it runs and packed into one compressed, read-only image that
# the iPad keeps in RAM.  Nothing of it is fetched from this machine while it
# runs: once the iPad has it, the cable can go.
#
#   ui/apps/web/web-runtime.sh build   the Alpine tree (devices/a5/build/webroot), slate-web
#                                      in it, then `pack` (~25 min under emulation)
#   ui/apps/web/web-runtime.sh pack    the image from that tree: FFmpeg with only the decoders
#                                      the iPad can use (ffmpeg-min.sh), stubs for Mesa's GL
#                                      (stubgl.py), the closure of what runs (slim.py), then
#                                      devices/a5/build/web-runtime.sqfs and its .sha256
#   ui/apps/web/web-runtime.sh push    copy it to the iPad over the cable (scp, 10.55.0.2) and
#                                      start it there (slate-web-runtime install); after that
#                                      the iPad needs nothing from this machine
#
# The image's SHA-256 is built into Slate OS (/etc/slate/web/runtime.sha256,
# ./cascadia a5 build): the iPad takes no other image, whoever sends it.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/../../.." && pwd)"
W="$REPO/devices/a5/build/webroot"
OUT="$REPO/devices/a5/build/web-runtime"            # ffmpeg, stubs, slim tree
IMG="$REPO/devices/a5/build/web-runtime.sqfs"
FF=ffmpeg-8.1.3.tar.xz                              # Alpine 3.24's release, same ABI
FF_SHA=7138d28c96d9d3e3af4ee3d8cad72741f8ffb40da90c1112235dea3ecd3178a3   # signature checked 2026-12-02
STUBS="libEGL.so.1 libGL.so.1 libaom.so.3"           # slim.py, STUBS
ALPINE=alpine:3.24
PKGS="alpine-baselayout busybox musl-utils ca-certificates webkit2gtk-4.1 xorg-server xf86-video-fbdev
xf86-input-evdev gst-plugins-base gst-plugins-good gst-plugins-bad gst-libav font-dejavu svkbd"
D=(docker)
docker info >/dev/null 2>&1 || D=(sg docker -c)
# without the docker group in this shell, through sg -- whose sh cannot read
# bash's $'...' quoting, so the command goes to it as a bash script
run() {
    if [ "${D[0]}" = docker ]; then docker "$@"; return; fi
    local f rc=0; f=$(mktemp); printf '%q ' docker "$@" > "$f"
    sg docker -c "bash $f" || rc=$?; rm -f "$f"; return $rc
}

pack() {
    [ -x "$W/usr/local/bin/slate-web" ] || { echo "no tree: $0 build" >&2; exit 1; }
    mkdir -p "$OUT" "$REPO/devices/a5/build/cache/ffmpeg"
    C="$REPO/devices/a5/build/cache/ffmpeg"
    [ -f "$C/$FF" ] || curl -sSfL -o "$C/$FF" "https://ffmpeg.org/releases/$FF"
    echo "$FF_SHA  $C/$FF" | sha256sum -c --quiet || { echo "$FF: wrong checksum" >&2; exit 1; }
    if [ ! -f "$OUT/ffmpeg/usr/lib/libavcodec.so.62" ]; then
        echo "FFmpeg, decoders only (~10 min under emulation)"
        run run --rm --platform linux/arm/v7 -v "$C":/c:ro -v "$OUT":/out -v "$HERE":/src:ro "$ALPINE" \
            sh /src/ffmpeg-min.sh "/c/$FF" /out/ffmpeg >/dev/null
    fi
    run run --rm --platform linux/arm/v7 -v "$W":/full:ro -v "$OUT":/out -v "$HERE":/src:ro "$ALPINE" sh -ec "
        apk -q add python3 gcc musl-dev >/dev/null
        rm -rf /out/override && mkdir -p /out/override/usr/lib /out/stubs
        cp -a /out/ffmpeg/usr/lib/. /out/override/usr/lib/
        for l in $STUBS; do
            python3 /src/stubgl.py \$(readlink -f /full/usr/lib/\$l) /out/stubs/\$l.c >/dev/null
            gcc -O2 -fno-builtin -w -shared -fPIC -Wl,-soname,\$l -o /out/override/usr/lib/\$l /out/stubs/\$l.c
        done"
    run run --rm -v "$W":/full:ro -v "$OUT":/out -v "$HERE":/src:ro -v "$(dirname "$IMG")":/img "$ALPINE" sh -ec "
        apk -q add python3 squashfs-tools >/dev/null
        python3 /src/slim.py /full /out/slim /out/override
        # 256K blocks: 3% smaller than 128K, and not the 1M that makes each
        # first touch of a page decompress a megabyte on the iPad
        mksquashfs /out/slim /img/web-runtime.sqfs.new -noappend -comp xz -Xbcj arm -b 262144 \
            -all-root -no-xattrs -quiet >/dev/null
        mv /img/web-runtime.sqfs.new /img/web-runtime.sqfs
        chown $(id -u):$(id -g) /img/web-runtime.sqfs"
    (cd "$(dirname "$IMG")" && sha256sum web-runtime.sqfs > web-runtime.sqfs.sha256)
    ls -l "$IMG"; cat "$IMG.sha256"
}

case "${1:-}" in
build)
    mkdir -p "$W"
    run run --rm --platform linux/arm/v7 -v "$W":/out "$ALPINE" sh -c "apk -q --root /out --initdb --arch armv7 \
        --keys-dir /etc/apk/keys --repositories-file /etc/apk/repositories add $(echo $PKGS) && \
        mkdir -p /out/etc/X11/xorg.conf.d /out/usr/local/bin && touch /out/app.conf /out/usr/local/bin/slate-runas /out/etc/resolv.conf"
    "$0" slate-web
    pack
    ;;
slate-web)
    run run --rm --platform linux/arm/v7 -v "$W":/out -v "$HERE":/src:ro "$ALPINE" sh -c 'apk -q add gcc musl-dev pkgconf \
        webkit2gtk-4.1-dev >/dev/null && gcc -O2 -Wall -o /out/usr/local/bin/slate-web /src/slate-web.c \
        $(pkg-config --cflags --libs webkit2gtk-4.1 gtk+-3.0)'
    ;;
pack) pack ;;
push)
    [ -f "$IMG" ] || { echo "no image: $0 pack" >&2; exit 1; }
    K=(-i "${KEY:-$HOME/.ssh/cascadia}" -o BatchMode=yes -o ConnectTimeout=8 -o UserKnownHostsFile="$REPO/devices/a5/build/known_hosts")
    H="root@${IPAD:-10.55.0.2}"
    # into RAM, where it will live; checked against the hash in its Slate OS
    # and mounted by the iPad itself
    ssh "${K[@]}" "$H" 'mkdir -p /var/lib/slate-web && chmod 700 /var/lib/slate-web'
    # through ssh, not scp: the iPad's dropbear has no sftp-server
    ssh "${K[@]}" "$H" 'cat > /var/lib/slate-web/incoming.sqfs' < "$IMG"
    ssh "${K[@]}" "$H" /usr/local/bin/slate-web-runtime install /var/lib/slate-web/incoming.sqfs
    ;;
*) sed -n '2,20p' "$0" | sed 's/^# \{0,1\}//'; exit 2 ;;
esac
