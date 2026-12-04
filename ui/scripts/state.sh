#!/usr/bin/env bash
# The iPad's Slate OS state, kept on this computer (nothing is written to the
# iPad's flash).
#
#   ui/scripts/state.sh pull [--with-wifi] [--no-apps]   iPad -> STATE
#   ui/scripts/state.sh push                             STATE -> iPad (after a boot)
#   ui/scripts/state.sh bake                             STATE -> the next boot image
#   ui/scripts/state.sh show
#
# STATE is devices/a5/build/k93/state/slate-state.tar.gz (not in git: it can
# hold Wi-Fi keys, notes, pictures).  `bake` unpacks it into the board's
# keep layer (devices/a5/build/k93/keep), which every ./cascadia k93 build
# copies into the image: the next boot starts with it.  `bake --clear`
# takes it out again.
set -euo pipefail
UI="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
REPO="$(cd "$UI/.." && pwd)"
SSH=(ssh -i "${KEY:-$HOME/.ssh/cascadia}" -o BatchMode=yes -o ConnectTimeout=8 -o UserKnownHostsFile="$REPO/devices/a5/build/known_hosts" "root@${IPAD:-10.55.0.2}")
DIR="$REPO/devices/a5/build/k93/state"
STATE="$DIR/slate-state.tar.gz"
KEEP="$REPO/devices/a5/build/k93/keep"
mkdir -p "$DIR"
chmod 700 "$DIR"

case "${1:-}" in
pull)
    shift
    "${SSH[@]}" "/usr/local/bin/slate-state export $*" > "$STATE.new"
    mv "$STATE.new" "$STATE"
    chmod 600 "$STATE"
    echo "pulled: $STATE ($(stat -c %s "$STATE") bytes)"
    tar -tzf "$STATE" | sed 's|/.*||' | sort -u | sed 's/^/    /'
    ;;
push)
    [ -s "$STATE" ] || { echo "error: no $STATE -- pull first" >&2; exit 1; }
    "${SSH[@]}" "/usr/local/bin/slate-state import" < "$STATE"
    "${SSH[@]}" "/usr/local/bin/cascadia-ui-stop >/dev/null 2>&1; /usr/local/bin/cascadia-ui-session --background"
    ;;
bake)
    if [ "${2:-}" = --clear ]; then
        for p in etc/cascadia-ui etc/slate usr/local/slate home/slate root etc/wifi/networks; do rm -rf "${KEEP:?}/$p"; done
        echo "cleared from $KEEP: the next image has no saved state"
        exit 0
    fi
    [ -s "$STATE" ] || { echo "error: no $STATE -- pull first" >&2; exit 1; }
    mkdir -p "$KEEP"
    tar -xzf "$STATE" -C "$KEEP"
    echo "baked into $KEEP: the next ./cascadia k93 build carries it"
    ;;
show)
    [ -s "$STATE" ] && tar -tvzf "$STATE" | head -40 || echo "no $STATE"
    ;;
*)
    sed -n '2,16p' "$0" | sed 's/^# \{0,1\}//'
    exit 2 ;;
esac
