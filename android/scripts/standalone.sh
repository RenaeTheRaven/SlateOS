#!/usr/bin/env bash
#
# The store a tablet carries itself (STANDALONE_INSTALL_PROPOSAL.md, stage
# 2c-ro): made here, on the computer, from the store the cable serves.
# android/scripts/ios-standalone.sh store-install then has iOS copy it to
# /slate on its System partition, and the launcher's STORE_KIND=flash reads
# it from there.
#
#   standalone.sh seed-image   (Android stopped) a working copy of data.img,
#                              data-seed-work.img, served as the block device
#                              "seed" after `store.sh up`: boot Android on it
#                              (DATA_NBD_NAME=seed), take out what a seed
#                              should not hold, stop Android
#   standalone.sh seed         data-seed.sfs from that copy: a read-only
#                              SquashFS of /data, without caches and logs
#   standalone.sh pack         $STORE/standalone: system.sfs recompressed with
#                              zstd (a quarter smaller than the build's lz4)
#                              in 64 KiB blocks (SFS_BLOCK),
#                              ramdisk.img, gpu/sgx2d, data-seed.sfs if there
#                              is one, and MANIFEST.sha256
#   standalone.sh status       sizes, and the room they need on iOS's System
#
# The seed holds what data.img held when it was copied: the Wi-Fi network's
# name and key among it.  It is not for publication; it stays in the store
# directory and on the owner's own tablet.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
STORE="${STORE:-/mnt/development/SlateAndroid/store}"
PACK="$STORE/standalone"
IMAGE="${IMAGE:-alpine:3.24}"
# SquashFS block size of the images the tablet carries.  A page that has to
# be read again costs a whole block from the flash (8.9 MB/s) and its
# decompression: with 128 KiB blocks the tablet read 324 MiB of image to get
# back 337 MiB of pages, twice what tightly used blocks would need
# (2026-12-04).  Measured on the iPad the same day: 64 KiB reads 44% less
# than 128 KiB in the application-switching test for 5 MB more image;
# 32 KiB (SFS_BLOCK=32768) gains a little more for another 4 MB, which iOS's
# System partition does not have to spare.  SFS_BLOCK=131072 is the old value.
SFS_BLOCK="${SFS_BLOCK:-65536}"

say()  { printf '==> %s\n' "$*"; }
note() { printf '    %s\n' "$*"; }
fail() { printf 'error: %s\n' "$*" >&2; exit 1; }
dock() {
    if docker info >/dev/null 2>&1; then docker "$@"
    else sg docker -c "docker $(printf '%q ' "$@")"; fi
}
# a script for the container, as a file: `sg` hands its command to /bin/sh,
# which does not read what bash's %q makes of several lines
in_container() {    # NAME [docker run options...]; the script on stdin
    local name="$1"; shift
    mkdir -p "$PACK"
    cat > "$PACK/.$name.sh"
    dock run --rm --privileged "$@" -v "$STORE":/store -e OWNER="$(id -u):$(id -g)" "$IMAGE" sh -e "/store/standalone/.$name.sh"
    local r=$?
    rm -f "${PACK:?}/.${name:?}.sh"
    return $r
}

cmd_seed_image() {
    [ -s "$STORE/data.img" ] || fail "no $STORE/data.img"
    say "copying data.img (the tablet's Android must be stopped: slate-android stop)"
    cp --sparse=always "$STORE/data.img" "$STORE/data-seed-work.img"
    note "now: android/scripts/store.sh up; on the tablet DATA_NBD_NAME=seed in /etc/slate-android/store.conf; slate-android start"
}

# What a seed leaves out: other people's caches and this project's test files.
SEED_EXCLUDES='lost+found media/0/* local/tmp/* tombstones/* anr/* backup/* cache/* system/dropbox/* system/usagestats/* system/procstats/* misc/logd/* data/*/cache/* data/*/code_cache/* user_de/0/*/cache/* user_de/0/*/code_cache/* system/package_cache/*'

cmd_seed() {
    [ -s "$STORE/data-seed-work.img" ] || fail "no $STORE/data-seed-work.img: $0 seed-image"
    mkdir -p "$PACK"
    say "data-seed.sfs (a privileged container: it mounts the image, read-only, to keep owners and labels)"
    in_container seed -v /dev:/dev -e EX="$SEED_EXCLUDES" -e SFS_BLOCK="$SFS_BLOCK" <<'SH'
        apk add --no-cache squashfs-tools >/dev/null 2>&1
        mkdir /d
        mount -o loop,ro,noload /store/data-seed-work.img /d
        rm -f /store/standalone/data-seed.sfs.new
        # shellcheck disable=SC2086
        mksquashfs /d /store/standalone/data-seed.sfs.new -comp zstd -Xcompression-level 19 -b $SFS_BLOCK \
            -xattrs -noappend -no-progress -wildcards -e $EX >/store/standalone/data-seed.log 2>&1
        umount /d
        chown $OWNER /store/standalone/data-seed.sfs.new /store/standalone/data-seed.log
SH
    mv "$PACK/data-seed.sfs.new" "$PACK/data-seed.sfs"
    note "$(du -m --apparent-size "$PACK/data-seed.sfs" | cut -f1) MiB"
}

cmd_pack() {
    [ -s "$STORE/system.sfs" ] && [ -s "$STORE/ramdisk.img" ] || fail "no images in $STORE: android/scripts/store.sh images"
    mkdir -p "$PACK/gpu"
    say "system.sfs, recompressed with zstd"
    in_container pack -e SFS_BLOCK="$SFS_BLOCK" <<'SH' || fail "the recompressed image is not the same tree as system.sfs"
        apk add --no-cache squashfs-tools attr >/dev/null 2>&1
        mkdir /w && cd /w
        unsquashfs -no-progress -xattrs -d a /store/system.sfs >/dev/null
        mksquashfs a /store/standalone/system.sfs.new -comp zstd -Xcompression-level 19 -b $SFS_BLOCK \
            -no-fragments -no-duplicates -xattrs -noappend -no-progress >/dev/null
        # the proof that nothing changed but the compression
        unsquashfs -no-progress -xattrs -d b /store/standalone/system.sfs.new >/dev/null
        for d in a b; do
            ( cd $d; getfattr -R -h -d -m - -e hex . 2>/dev/null | sha256sum
              find . -exec stat -c "%n %a %u %g %s %N" {} + | sort | sha256sum
              find . -type f -print0 | sort -z | xargs -0 sha256sum | sha256sum ) > /w/$d.sum
        done
        cmp /w/a.sum /w/b.sum
        chown $OWNER /store/standalone/system.sfs.new
SH
    mv "$PACK/system.sfs.new" "$PACK/system.sfs"
    note "labels, owners, modes and every file equal to system.sfs; $(du -m --apparent-size "$STORE/system.sfs" | cut -f1) -> $(du -m --apparent-size "$PACK/system.sfs" | cut -f1) MiB"
    cp "$STORE/ramdisk.img" "$PACK/ramdisk.img"
    if [ -r "$STORE/gpu/sgx2d/pack.txt" ]; then
        rm -rf "${PACK:?}/gpu/sgx2d"; cp -r "$STORE/gpu/sgx2d" "$PACK/gpu/sgx2d"
    else
        note "no GPU data in $STORE/gpu/sgx2d: the tablet would draw in software"
    fi
    [ -s "$PACK/data-seed.sfs" ] || note "no data-seed.sfs: Android would start on an empty /data every time ($0 seed)"
    ( cd "$PACK" && find . -type f ! -name MANIFEST.sha256 ! -name '*.log' | sort | xargs sha256sum > MANIFEST.sha256 )
    rm -f "${PACK:?}"/*.log
    cmd_status
}

cmd_status() {
    [ -d "$PACK" ] || fail "nothing packed yet"
    ( cd "$PACK" && find . -type f | sort | xargs du -k --apparent-size | awk '{ printf "    %7.1f MiB  %s\n", $1 / 1024, $2; s += $1 } END { printf "    %7.1f MiB  in all\n", s / 1024 }' )
}

case "${1:-}" in
    seed-image) cmd_seed_image ;;
    seed) cmd_seed ;;
    pack) cmd_pack ;;
    status) cmd_status ;;
    *) sed -n '3,24p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'; exit 1 ;;
esac
