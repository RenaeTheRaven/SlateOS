#!/usr/bin/env bash
# Doom for Slate OS: doomgeneric (GPL-2.0) with the Slate backend
# (framebuffer, touch, sound: this directory) and Freedoom's freedoom1.wad
# (BSD-3-Clause), as a Slate Store package source.
#
#   ui/apps/doom/build.sh OUT_DIR      -> OUT_DIR/doom/ for scripts/repo-build.sh
#
# Pinned: doomgeneric at DG_COMMIT, Freedoom 0.13.0 by the SHA-256 of its
# release (as its signed CHECKSUM file gives it).  Built static for ARMv7 in
# the project's build image.  The package carries both licences and
# SOURCE.txt, which says where the exact sources are (the repository also
# gets doom-src-<version>.tar.gz next to the package, for the GPL).
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
UI="$(cd "$HERE/../.." && pwd)"
REPO="$(cd "$UI/.." && pwd)"
OUT=${1:?usage: build.sh OUT_DIR}
TP="$UI/build/third_party"
DG_COMMIT=e257a09527062bfb986b6e5e0780839b6cbd5b71
FD_VER=0.13.0
FD_SHA256=3f9b264f3e3ce503b4fb7f6bdcb1f419d93c7b546f4df3e874dd878db9688f59
VERSION=0.4.3

# doomgeneric, at the pinned commit
if [ ! -d "$TP/doomgeneric/.git" ]; then
    git clone -q https://github.com/ozkl/doomgeneric.git "$TP/doomgeneric"
fi
[ "$(git -C "$TP/doomgeneric" rev-parse HEAD)" = "$DG_COMMIT" ] || {
    git -C "$TP/doomgeneric" fetch -q --depth 1 origin "$DG_COMMIT"; git -C "$TP/doomgeneric" checkout -q "$DG_COMMIT"; }

# Freedoom
mkdir -p "$TP/freedoom"
z="$TP/freedoom/freedoom-$FD_VER.zip"
[ -s "$z" ] || curl -fsSL -o "$z" "https://github.com/freedoom/freedoom/releases/download/v$FD_VER/freedoom-$FD_VER.zip"
echo "$FD_SHA256  $z" | sha256sum -c --quiet - || { echo "error: Freedoom's zip does not match its SHA-256" >&2; exit 1; }

# build: the engine as Makefile.linuxvt lists it, our backend and sound in
# place of the linuxvt one
SRC="dummy am_map doomdef doomstat dstrings d_event d_items d_iwad d_loop d_main d_mode d_net f_finale f_wipe g_game
hu_lib hu_stuff info i_cdmus i_endoom i_joystick i_scale i_sound i_system i_timer memio m_argv m_bbox m_cheat m_config
m_controls m_fixed m_menu m_misc m_random p_ceilng p_doors p_enemy p_floor p_inter p_lights p_map p_maputl p_mobj
p_plats p_pspr p_saveg p_setup p_sight p_spec p_switch p_telept p_tick p_user r_bsp r_data r_draw r_main r_plane r_segs
r_sky r_things sha1 sounds statdump st_lib st_stuff s_sound tables v_video wi_stuff w_checksum w_file w_main w_wad
z_zone w_file_stdc i_input i_video doomgeneric mus2mid"
files=""
for s in $SRC; do files="$files /tp/doomgeneric/doomgeneric/$s.c"; done
mkdir -p "$UI/build/doom"
user=()
[ "$(uname -s)" = Linux ] && user=(--user "$(id -u):$(id -g)")
docker run --rm "${user[@]}" -v "$TP":/tp:ro -v "$HERE":/slate:ro -v "$UI/build/doom":/out "${IMAGE:-cascadia-build}" \
    sh -c "arm-linux-gnueabihf-gcc -O2 -march=armv7-a -mtune=cortex-a9 -mfpu=neon -mfloat-abi=hard -w \
        -DNORMALUNIX -DLINUX -D_DEFAULT_SOURCE -DFEATURE_SOUND -I/slate/stub -I/tp/doomgeneric/doomgeneric \
        $files /slate/doomgeneric_slate.c /slate/i_slatesound.c -o /out/doomgeneric -static -lm -lpthread \
        && arm-linux-gnueabihf-strip /out/doomgeneric"
ls -l "$UI/build/doom/doomgeneric"

# the package source
P="$OUT/doom"
rm -rf "$P"; mkdir -p "$P/payload"
cp "$UI/build/doom/doomgeneric" "$P/payload/"
unzip -q -o -j "$z" "freedoom-$FD_VER/freedoom1.wad" "freedoom-$FD_VER/COPYING.txt" -d "$P/payload/"
mv "$P/payload/COPYING.txt" "$P/payload/FREEDOOM-COPYING.txt"
cp "$TP/doomgeneric/LICENSE" "$P/payload/DOOMGENERIC-LICENSE.txt"
# the cover in the Games library: Freedoom's own title picture
python3 -I "$HERE/wad-cover.py" "$P/payload/freedoom1.wad" "$P/payload/cover.ppm"
cat > "$P/payload/run.sh" <<'EOF'
#!/bin/sh
# Doom (Freedoom) on Slate OS.  It runs as the user slate, not root: its
# saves and settings go to the folder Slate OS gives it ($SLATE_DATA), the
# package's own folder being read only to it.
cd "$(dirname "$0")"
D=${SLATE_DATA:-${HOME:-/tmp}/.doom}
mkdir -p "$D"
exec ./doomgeneric -iwad freedoom1.wad -savedir "$D" -configdir "$D" "$@"
EOF
chmod 755 "$P/payload/run.sh"
cat > "$P/payload/SOURCE.txt" <<EOF
Doom for Slate OS $VERSION

The engine is doomgeneric (GPL-2.0, DOOMGENERIC-LICENSE.txt),
https://github.com/ozkl/doomgeneric at commit $DG_COMMIT,
with Slate OS's backend (ui/apps/doom/ of Project Cascadia: framebuffer,
touch controls, sound).  The game data is Freedoom $FD_VER, freedoom1.wad
(BSD-3-Clause, FREEDOOM-COPYING.txt), https://freedoom.github.io.
The complete corresponding source of this build is doom-src-$VERSION.tar.gz,
next to this package in the repository it came from.
EOF
cat > "$P/app.manifest" <<EOF
name=Doom
icon=gamepad-2
color=#a3302a
exec=run.sh
sizes=small,medium,wide
version=$VERSION
fullscreen=yes
type=game
cover=cover.ppm
EOF
cat > "$P/store.meta" <<EOF
category=Games
summary=Freedoom: the classic, free to play
description=Doom on its open-source engine (doomgeneric, GPL-2.0) with Freedoom's free game data (BSD). Touch controls: move with the pad, Fire and Use on the right, Menu at the top. Home returns to Slate OS.
arch=armv7
boards=k93,p105
min_ram_mb=96
featured=yes
EOF
# the corresponding source, for the repository
tar --sort=name --owner=0 --group=0 --numeric-owner --mtime="@0" -C "$TP" --exclude=.git -czf "$OUT/doom-src-$VERSION.tar.gz" \
    doomgeneric -C "$HERE" doomgeneric_slate.c i_slatesound.c build.sh stub
echo "ok: $P (and $OUT/doom-src-$VERSION.tar.gz)"
