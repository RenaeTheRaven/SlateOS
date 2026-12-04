#!/usr/bin/env python3
"""dyldsect.py CACHE NAME...: the segments and sections of the images in a
32-bit dyld shared cache whose path contains NAME.  Names and sizes only."""
import struct, sys, mmap
f = open(sys.argv[1], 'rb'); m = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)
print('magic', m[:16].rstrip(b'\0').decode())
mo, mc, io, ic = struct.unpack_from('<IIII', m, 16)
maps = [struct.unpack_from('<QQQII', m, mo + i * 32) for i in range(mc)]
def off(addr):
    for a, s, fo, _, _ in maps:
        if a <= addr < a + s: return addr - a + fo
    return None
for i in range(ic):
    addr, mt, ino, po, pad = struct.unpack_from('<QQQII', m, io + i * 32)
    path = m[po:m.find(b'\0', po)].decode()
    if not any(n.lower() in path.lower() for n in sys.argv[2:]): continue
    o = off(addr)
    magic, cpu, sub, ft, ncmds, sz, flags = struct.unpack_from('<IiiIIII', m, o)
    print('\n%s\n  at %#x (file %#x), %d load commands' % (path, addr, o, ncmds))
    p = o + 28
    for _ in range(ncmds):
        cmd, cs = struct.unpack_from('<II', m, p)
        if cmd == 1:
            seg = m[p + 8:p + 24].rstrip(b'\0').decode()
            va, vs, fo, fs, mp, ip, ns, fl = struct.unpack_from('<IIIIiiII', m, p + 24)
            print('  segment %-12s %9d bytes' % (seg, vs))
            for k in range(ns):
                q = p + 56 + k * 68
                sn = m[q:q + 16].rstrip(b'\0').decode(); sg = m[q + 16:q + 32].rstrip(b'\0').decode()
                sa, ss, so = struct.unpack_from('<III', m, q + 32)
                print('      %-18s %9d bytes' % (sn, ss))
        p += cs
