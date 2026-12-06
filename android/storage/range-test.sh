#!/usr/bin/env bash
#
# The container-in-ranges experiment (android/storage/README.md): Android's
# data file system inside the ranges iOS gave a test file, on a simulated
# volume whose other bytes stand for the owner's data.  Emulator only,
# synthetic data.  Nothing here writes to an iPad.
#
#   range-test.sh NAME EXTENTS.json [SCALE] [CUTS] [early-clean]
#
# EXTENTS.json: [[first 8192-byte block, blocks], ...] in the file's order,
# as ipad-runs/20261206-storage/hfsx.py writes it.  SCALE (default 4) divides
# positions and lengths so the run stays small; the number of ranges and their
# proportions are kept.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
OUT="${OUT:-/mnt/development/SlateAndroid/storage-test}"
INST="${INST:-3}"
name="${1:?a name}"; ext="${2:?the extent list}"; scale="${3:-4}"; cuts="${4:-150}"; ctl="${5:-}"
W="$OUT/$name"
mkdir -p "$W"
GEN="$OUT/gen"
[ -s "$GEN/ops" ] || python3 -I "$HERE/cutlog.py" gen "$GEN"
[ -x "$OUT/bin/dmrange" ] || { echo "build dmrange first (android/storage/dmrange.c, static, ARM)" >&2; exit 1; }
export INSTANCE=$INST WORK="$W" AUTOSTART=0 DATALOG=1
"$REPO/android/qemu/run.sh" stop >/dev/null 2>&1 || true
rm -f "$W/data.img" "$W/base.img" "$W/fs.img" "$W/data.wlog"
HDR=2048                                    # sectors: 1 MiB for the marker
python3 -I - "$ext" "$scale" "$HDR" "$W" <<'PY'
import json, sys, random
ext, scale, hdr, w = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), sys.argv[4]
e = json.load(open(ext))
base = min(s for s, n in e)
r = [(((s - base) // scale + 128) * 16, (n // scale) * 16) for s, n in e]      # sectors; 1 MiB before the first
srt = sorted(r)
assert all(a[0] + a[1] <= b[0] for a, b in zip(srt, srt[1:])), 'ranges overlap'
total = sum(n for _, n in r)
vol = max(s + n for s, n in r) + 2048
open(w + '/ranges', 'w').write(''.join('%d %d\n' % x for x in r))
def table(skip, take):
    out, pos = [], 0
    for s, n in r:
        if skip >= n:
            skip -= n; continue
        s, n = s + skip, n - skip; skip = 0
        n = min(n, take - pos)
        if n <= 0: break
        out.append('%d %d linear VOLUME %d\n' % (pos, n, s)); pos += n
    return ''.join(out)
open(w + '/hdr.table', 'w').write(table(0, hdr))
open(w + '/data.table', 'w').write(table(hdr, total - hdr))
open(w + '/sizes', 'w').write('%d %d %d\n' % (vol, total, total - hdr))
rnd = random.Random(1)
with open(w + '/data.img', 'wb') as f:      # every byte outside the ranges stands for somebody else's data
    left = vol * 512
    while left:
        c = rnd.randbytes(min(left, 1 << 22)); f.write(c); left -= len(c)
print('volume %.1f MiB, container %.1f MiB in %d ranges (%.2f to %.1f MiB), scale 1/%d' % (
    vol / 2048, total / 2048, len(r), min(n for _, n in r) / 2048, max(n for _, n in r) / 2048, scale))
PY
read -r VOLS TOTAL FSS < "$W/sizes"
truncate -s $((FSS * 512)) "$W/fs.img"
/usr/sbin/mke2fs -q -t ext4 -F -L userdata -m 0 "$W/fs.img"
python3 -I - "$W" "$HDR" <<'PY'
import sys
w, hdr = sys.argv[1], int(sys.argv[2])
r = [tuple(int(x) for x in l.split()) for l in open(w + '/ranges')]
m = b'SLATE-CONTAINER v1 state=clean session=0\n'
with open(w + '/fs.img', 'rb') as fs, open(w + '/data.img', 'r+b') as vol:
    head = m + bytes(hdr * 512 - len(m))
    hpos = 0
    for s, n in r:
        vol.seek(s * 512); left = n * 512
        while left:
            if hpos < len(head):
                c = head[hpos:hpos + min(left, 1 << 22)]; hpos += len(c)
            else:
                c = fs.read(min(left, 1 << 22))
            vol.write(c); left -= len(c)
    assert fs.read(1) == b''
PY
cp --sparse=always "$W/data.img" "$W/base.img"
"$REPO/android/qemu/run.sh" start
q() { "$REPO/android/qemu/run.sh" ssh "$@"; }
n=0; until q true 2>/dev/null; do n=$((n + 1)); [ $n -lt 90 ] || { echo "the emulator did not answer" >&2; exit 1; }; sleep 2; done
tar -C "$OUT" -cf - gen | q 'mkdir -p /tmp && tar -C /tmp -xf -'
tar -C "$W" -cf - hdr.table data.table | q 'tar -C /tmp -xf -'
q 'cat > /tmp/dmrange && chmod +x /tmp/dmrange' < "$OUT/bin/dmrange"
q 'cat > /tmp/guest-range.sh' < "$HERE/guest-range.sh"
ops=$(wc -l < "$GEN/ops")
q "sh /tmp/guest-range.sh 'noatime,nosuid,nodev' $((ops * 7 / 10)) $ctl" | tee "$W/workload.txt"
"$REPO/android/qemu/run.sh" stop >/dev/null          # the plug is pulled in session 2
{
    echo "== $name: ext4 in $(wc -l < "$W/ranges") ranges of a volume, two sessions, marker"
    python3 -I "$HERE/cutlog.py" info "$W/data.wlog"
    for model in ordered volatile; do
        python3 -I "$HERE/cutlog.py" check "$W/base.img" "$W/data.wlog" --gen "$GEN" --model $model --cuts "$cuts" \
            --ranges "$W/ranges" --header-sectors $HDR --keep-failures "$W/failures-$model" || true
    done
} 2>&1 | tee "$W/result.txt"
