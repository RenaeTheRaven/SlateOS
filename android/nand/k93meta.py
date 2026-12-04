#!/usr/bin/env python3
"""Decode k93scan's metadata records (24 bytes each): k93meta.py FILE [--rows N]"""
import sys, struct, collections
d = open(sys.argv[1], 'rb').read()
n = len(d) // 24
st = collections.Counter(); ty = collections.Counter()
rows = []
for i in range(n):
    r = d[i*24:(i+1)*24]
    die, s, blk, pg = r[0], r[1], r[2] | r[3] << 8, r[4]
    m = r[8:]
    st[s] += 1
    if s in (0x40, 0x42):
        ty[(m[0], m[1])] += 1
        rows.append((die, blk, pg, m[0], m[1], int.from_bytes(m[2:8], 'little'), struct.unpack('<I', m[8:12])[0], struct.unpack('<I', m[12:16])[0]))
print('records', n, 'status', {hex(k): v for k, v in sorted(st.items())}, 'type/flags', dict(ty))
k = int(sys.argv[3]) if len(sys.argv) > 3 else 4
for a in range(0, len(rows), max(1, len(rows) // 6)):
    for r in rows[a:a + k]:
        print('die %d blk %4d pg %3d type %d flags %d seq %#x f8 %#x f12 %#x' % r)
