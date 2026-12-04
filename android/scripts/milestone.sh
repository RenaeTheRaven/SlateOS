#!/usr/bin/env bash
#
# Recovery milestones: a build of the Android edition that worked on the
# iPad, kept whole, so that later work can be undone.
#
#   android/scripts/milestone.sh save NAME     keep the store's system.sfs and ramdisk.img,
#                                              the boot bundle, and the commit they were built from
#   android/scripts/milestone.sh restore NAME  put them back (stop Android on the iPad first)
#   android/scripts/milestone.sh list
#
# Kept in /mnt/development/SlateAndroid/milestones/NAME (not in git; the
# commit is tagged milestone/NAME).  data.img is NOT kept: it is the
# tablet's own state (accounts, Wi-Fi keys, installed applications), it
# changes while Android runs, and every system image here boots on it.
# The source is restored with git: `git checkout milestone/NAME`, then
# android/scripts/build.sh build.
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
REPO="$(cd "$HERE/.." && pwd)"
STORE="${STORE:-/mnt/development/SlateAndroid/store}"
KEEP="${KEEP:-/mnt/development/SlateAndroid/milestones}"
BUNDLE="$REPO/devices/a5/output/staging-bundle.bin"

say()  { printf '==> %s\n' "$*"; }
fail() { printf 'error: %s\n' "$*" >&2; exit 1; }

case "${1:-}" in
save)
    n="${2:?a name}"; d="$KEEP/$n"
    [ ! -e "$d" ] || fail "$d exists"
    [ -z "$(git -C "$REPO" status --porcelain --untracked-files=no)" ] || fail "uncommitted changes: commit first, the milestone names a commit"
    ( cd "$STORE" && sha256sum -c images.sha256 >/dev/null ) || fail "the store's images do not match images.sha256"
    mkdir -p "$d"
    cp --reflink=auto "$STORE/system.sfs" "$STORE/ramdisk.img" "$BUNDLE" "$d/"
    ( cd "$d" && sha256sum system.sfs ramdisk.img staging-bundle.bin > SHA256SUMS )
    git -C "$REPO" rev-parse HEAD > "$d/COMMIT"
    git -C "$REPO" tag -f "milestone/$n" >/dev/null
    chmod a-w "$d"/system.sfs "$d"/ramdisk.img "$d"/staging-bundle.bin
    say "saved $d at $(cut -c1-12 "$d/COMMIT") (tag milestone/$n)"
    ;;
restore)
    n="${2:?a name}"; d="$KEEP/$n"
    [ -d "$d" ] || fail "no milestone $n"
    ( cd "$d" && sha256sum -c SHA256SUMS >/dev/null ) || fail "$d does not match its SHA256SUMS"
    cp --reflink=auto "$d/system.sfs" "$d/ramdisk.img" "$STORE/"
    chmod u+w "$STORE/system.sfs" "$STORE/ramdisk.img"
    ( cd "$STORE" && sha256sum system.sfs ramdisk.img > images.sha256 )
    mkdir -p "$(dirname "$BUNDLE")"
    cp --reflink=auto "$d/staging-bundle.bin" "$BUNDLE"; chmod u+w "$BUNDLE"
    say "restored $n (commit $(cut -c1-12 "$d/COMMIT")): the store and the boot bundle"
    say "source: git checkout milestone/$n"
    ;;
list)
    for d in "$KEEP"/*/; do
        [ -f "$d/COMMIT" ] && printf '%-40s %s  %s\n' "$(basename "$d")" "$(cut -c1-12 "$d/COMMIT")" "$(date -r "$d/COMMIT" '+%F %R')"
    done
    ;;
*) sed -n '3,17p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'; exit 1 ;;
esac
