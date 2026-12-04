#!/usr/bin/env python3
"""From k93scan's metadata records: what is on the flash, and the map of
logical blocks to pages (the newest copy of each wins).

  k93map.py META.bin              a summary
  k93map.py META.bin --where LBA [N]   die/block/page of N logical blocks
  k93map.py META.bin --map OUT    the whole map: u32 per logical block,
                                  (die * 2048 + block) * 256 + page, or ffffffff
  k93map.py META.bin --part LBA0.page INDEX OUT
                                  the request list for `k93scan pages`: every
                                  logical block of LwVM partition INDEX, in
                                  the partition's order (u32 where, u32 block)
"""
import sys, collections
import numpy as np

REC = np.dtype([('die', 'u1'), ('st', 'u1'), ('blk', '<u2'), ('pg', 'u1'), ('pad', 'u1', 3),
                ('type', 'u1'), ('flags', 'u1'), ('seq', 'u1', 6), ('f8', '<u4'), ('f12', '<u4')])


def load(path):
    r = np.fromfile(path, dtype=REC)
    seq = np.zeros(len(r), dtype=np.uint64)
    for i in range(6):
        seq |= r['seq'][:, i].astype(np.uint64) << np.uint64(8 * i)
    return r, seq


def build(r, seq):
    # logical blocks are below 2^21 (16 GiB); four pages of block 0 that carry
    # type 0 and something else in this field are not user data
    ok = ((r['st'] == 0x40) | (r['st'] == 0x42)) & (r['type'] == 0) & (r['f12'] < 2**21)
    idx = np.nonzero(ok)[0]
    lba = r['f12'][idx]
    order = np.lexsort((seq[idx], lba))          # by lba, then by sequence
    idx, lba = idx[order], lba[order]
    last = np.ones(len(lba), dtype=bool)
    last[:-1] = lba[1:] != lba[:-1]
    return idx[last], lba[last], len(lba)


def main():
    r, seq = load(sys.argv[1])
    live, lba, ncopies = build(r, seq)
    phys = (r['die'][live].astype(np.uint32) * 2048 + r['blk'][live]) * 256 + r['pg'][live]
    if len(sys.argv) > 2 and sys.argv[2] == '--where':
        first = int(sys.argv[3], 0); n = int(sys.argv[4], 0) if len(sys.argv) > 4 else 1
        m = dict(zip(lba.tolist(), live.tolist()))
        for l in range(first, first + n):
            i = m.get(l)
            print(l, 'unmapped' if i is None else '%d %d %d' % (r['die'][i], r['blk'][i], r['pg'][i]))
        return
    if len(sys.argv) > 5 and sys.argv[2] == '--part':
        import struct
        d = open(sys.argv[3], 'rb').read()
        h = d[:1024] + d[1040:8208]
        idx = int(sys.argv[4])
        begin, end = struct.unpack_from('<QQ', h, 0x200 + idx * 0x80 + 32)
        chunks = sorted((v & 0xfff, c) for c, v in enumerate(struct.unpack_from('<1024H', h, 0x800))
                        if v not in (0xf000, 0xf3ff) and v >> 12 == idx)
        assert [n for n, _ in chunks] == list(range(len(chunks))), 'chunk numbers are not 0..n-1'
        nblocks = min((end - begin + 8191) // 8192, len(chunks) * 2048)
        want = np.concatenate([np.arange(c * 2048, c * 2048 + 2048, dtype=np.uint32) for _, c in chunks])[:nblocks]
        full = np.full(max(int(lba.max()), int(want.max())) + 1, 0xffffffff, dtype='<u4')
        full[lba] = phys
        out = np.empty((nblocks, 2), dtype='<u4')
        out[:, 0] = full[want]
        out[:, 1] = want
        out.tofile(sys.argv[5])
        print('partition %d: %d logical blocks (%.1f MiB), %d of them without a page' % (
            idx, nblocks, nblocks * 8192 / 2**20, int((out[:, 0] == 0xffffffff).sum())))
        return
    if len(sys.argv) > 3 and sys.argv[2] == '--map':
        out = np.full(int(lba.max()) + 1, 0xffffffff, dtype='<u4')
        out[lba] = phys
        out.tofile(sys.argv[3])
        print('map of', len(out), 'logical blocks written')
        return
    print('pages read:', len(r))
    print('status:', {hex(k): v for k, v in sorted(collections.Counter(r['st'].tolist()).items())})
    good = (r['st'] == 0x40) | (r['st'] == 0x42)
    print('type of good pages:', {hex(k): v for k, v in sorted(collections.Counter(r['type'][good].tolist()).items())})
    print('user pages (type 0):', ncopies, ' distinct logical blocks:', len(lba), ' highest:', int(lba.max()),
          '(%.2f GiB at 8 KiB a block)' % (int(lba.max()) * 8192 / 2**30))
    print('live data: %.2f GiB;  stale copies: %d' % (len(lba) * 8192 / 2**30, ncopies - len(lba)))
    s = seq[good & (r['type'] == 0)]
    print('write sequence: %#x .. %#x' % (int(s.min()), int(s.max())))
    full = collections.Counter()
    per = collections.Counter(zip(r['die'].tolist(), r['blk'].tolist()))
    er = r['st'] == 0x49
    first_erased = collections.Counter(r['pg'][er].tolist())
    print('blocks seen:', len(per), ' blocks erased from page 0:', first_erased.get(0, 0),
          ' blocks partly written:', sum(v for k, v in first_erased.items() if k))
    for t in sorted(set(r['type'][good].tolist()) - {0}):
        sel = good & (r['type'] == t)
        pgs = collections.Counter(r['pg'][sel].tolist()).most_common(3)
        print('type %#x: %d pages; commonest page numbers %s; f8 %#x..%#x' % (
            t, int(sel.sum()), pgs, int(r['f8'][sel].min()), int(r['f8'][sel].max())))
    print('logical blocks 0..7:', [int(x) for x in np.isin(np.arange(8), lba)])


main()
