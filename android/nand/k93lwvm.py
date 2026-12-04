#!/usr/bin/env python3
"""The LwVM partition table from logical block 0 (a page as k93scan read gives it).
k93lwvm.py PAGE [--layout a|b]   prints the partitions and the chunk map's summary."""
import sys, struct
d = open(sys.argv[1], 'rb').read()
layouts = {'a': d[:1024] + d[1040:8208], 'b': d[:8192]}
want = sys.argv[3] if len(sys.argv) > 3 else None
for name, h in layouts.items():
    if want and name != want:
        continue
    print('layout %s (%s):' % (name, 'data is the page without its 16 metadata bytes at 1024' if name == 'a' else 'the first 8192 bytes as they are'))
    size, = struct.unpack_from('<Q', h, 0x20)
    n, = struct.unpack_from('<I', h, 0x28)
    print('  media size %d bytes (%.2f GiB), %d partitions' % (size, size / 2**30, n))
    m = struct.unpack_from('<1024H', h, 0x800)
    for i in range(min(n, 12)):
        r = h[0x200 + i * 0x80: 0x280 + i * 0x80]
        begin, end, attr = struct.unpack_from('<QQQ', r, 32)
        nm = r[56:56 + 72].decode('utf-16le', 'replace').split('\0')[0]
        chunks = sorted((v & 0xfff, c) for c, v in enumerate(m) if v not in (0xf000, 0xf3ff) and v >> 12 == i)
        print('  %d %-10s %8.1f MiB  begin %#x  attributes %#x  %d chunks of 16 MiB; first at disk chunks %s' % (
            i, nm, (end - begin) / 2**20, begin, attr, len(chunks), [c for _, c in chunks[:4]]))
    print('  chunk map: header %d, free %d, used %d' % (m.count(0xf000), m.count(0xf3ff), sum(1 for v in m if v not in (0xf000, 0xf3ff))))
