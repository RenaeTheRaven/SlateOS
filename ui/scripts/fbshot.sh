#!/usr/bin/env bash
# A picture of the iPad's screen, read from its framebuffer over ssh (read
# only), as a PNG here.
#
#   ui/scripts/fbshot.sh [OUT.png]       default: ui/build/shots/<time>.png
set -euo pipefail
UI="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
REPO="$(cd "$UI/.." && pwd)"
IPAD="${IPAD:-10.55.0.2}"
KEY="${KEY:-$HOME/.ssh/cascadia}"
KH="$REPO/devices/a5/build/known_hosts"
SSH=(ssh -i "$KEY" -o BatchMode=yes -o ConnectTimeout=8 -o StrictHostKeyChecking=accept-new -o UserKnownHostsFile="$KH" "root@$IPAD")
OUT="${1:-$UI/build/shots/$(date +%Y%m%d-%H%M%S).png}"
mkdir -p "$(dirname "$OUT")"
geo=$("${SSH[@]}" 'cd /sys/class/graphics/fb0 && echo $(cat virtual_size | tr , " ") $(cat stride) $(cat bits_per_pixel)')
raw=$(mktemp)
trap 'rm -f "$raw"' EXIT
"${SSH[@]}" "cat /dev/fb0" > "$raw"
python3 -I "$UI/scripts/fb2png.py" "$raw" "$OUT" $geo
echo "$OUT"
