#!/usr/bin/env bash
#
# What the iPad's panel is showing, as a PNG.
#
#   android/scripts/ipad-fbshot.sh OUT.png
#
# Reads the kernel's framebuffer over ssh from the outer Linux.  Not
# `screencap`: that asks SurfaceFlinger to render the screen again with GL
# (11 s of CPU on the iPad, and the screen stands still for it), and shows
# what SurfaceFlinger would draw, not what hwcomposer.k93 put on the panel.
set -euo pipefail
[ $# -eq 1 ] || { sed -n '3,10p' "$0" | sed 's/^# \{0,1\}//'; exit 1; }
IPAD="${IPAD:-10.55.0.2}"
SSH="ssh -i $HOME/.ssh/cascadia -o BatchMode=yes -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR -o ConnectTimeout=5 root@$IPAD"
RAW=$(mktemp)
trap 'rm -f "$RAW"' EXIT
# 1024x768, 4 bytes a pixel, B G R x
timeout 60 $SSH 'dd if=/dev/fb0 bs=4096 count=768 2>/dev/null' > "$RAW"
python3 - "$RAW" "$1" <<'PY'
import sys
from PIL import Image
d = open(sys.argv[1], 'rb').read()
assert len(d) == 1024 * 768 * 4, 'short read: %d bytes' % len(d)
Image.frombuffer('RGBA', (1024, 768), d, 'raw', 'BGRA', 0, 1).convert('RGB').save(sys.argv[2])
PY
echo "$1"
