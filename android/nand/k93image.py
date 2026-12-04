#!/usr/bin/env python3
"""A full image of the iPad 2's flash, as `k93scan raw` wrote it for the
request "every page in order": 2,097,152 records of one status byte and the
8224 bytes of the page (index = (die * 2048 + block) * 256 + page).

  k93image.py RAW check                 size, status bytes, kinds of pages
  k93image.py RAW toc                   every full block group's table of
                                        contents against its pages' own records
  k93image.py RAW parts                 the LwVM partitions
  k93image.py RAW part INDEX OUT        partition INDEX as an image file
                                        (unmapped blocks are zeros)
  k93image.py RAW sample N OUT.req      a request for `k93scan raw`: N pages
                                        spread over the written ones
  k93image.py RAW compare REQ REREAD    a second read of those pages against
                                        the image
  k93image.py RAW diff INDEX OLD.img    partition INDEX against an older image
                                        of it: how many 8 KiB blocks differ

Nothing here touches the tablet.  The rules of the layout are in
STORAGE_ARCHITECTURE.md section 9: a logical block is the newest (highest
sequence) page of type 0 that names it; page data is bytes 0-1023 and
1040-8207.
"""
import struct
import sys
import collections
import numpy as np

DIES, BLOCKS, PAGES = 4, 2048, 256
NPAGES = DIES * BLOCKS * PAGES
REC = np.dtype([('st', 'u1'), ('d0', 'u1', 1024),
                ('type', 'u1'), ('flags', 'u1'), ('seq', 'u1', 6), ('f8', '<u4'), ('f12', '<u4'),
                ('d1', 'u1', 7168), ('tail', 'u1', 16)])
assert REC.itemsize == 8225


def load(path):
    r = np.memmap(path, dtype=REC, mode='r')
    return r


def seq_of(r, sel=slice(None)):
    s = np.zeros(len(r['st'][sel]), dtype=np.uint64)
    q = np.asarray(r['seq'][sel])
    for i in range(6):
        s |= q[:, i].astype(np.uint64) << np.uint64(8 * i)
    return s


def good(st):
    return (st == 0x40) | (st == 0x42)


def build_map(r):
    """lba -> index of its newest page; also the number of user pages"""
    st = np.asarray(r['st']); ty = np.asarray(r['type']); f12 = np.asarray(r['f12'])
    idx = np.nonzero(good(st) & (ty == 0) & (f12 < 2**21))[0]
    lba = f12[idx]
    seq = seq_of(r, idx)
    order = np.lexsort((seq, lba))
    idx, lba = idx[order], lba[order]
    last = np.ones(len(lba), dtype=bool)
    last[:-1] = lba[1:] != lba[:-1]
    full = np.full(2**21, 0xffffffff, dtype=np.uint32)
    full[lba[last]] = idx[last]
    return full, len(lba), int(last.sum())


def page_data(r, i):
    return bytes(r['d0'][i]) + bytes(r['d1'][i])


def lwvm(r, m):
    assert m[0] != 0xffffffff, 'logical block 0 has no page'
    h = page_data(r, int(m[0]))
    size, = struct.unpack_from('<Q', h, 0x20)
    n, = struct.unpack_from('<I', h, 0x28)
    parts = []
    for i in range(n):
        o = 0x200 + i * 0x80
        begin, end, attr = struct.unpack_from('<QQQ', h, o + 32)
        name = h[o + 56:o + 128].decode('utf-16-le', 'replace').split('\0')[0]
        chunks = sorted((v & 0xfff, c) for c, v in enumerate(struct.unpack_from('<1024H', h, 0x800))
                        if v not in (0xf000, 0xf3ff) and v >> 12 == i)
        assert [k for k, _ in chunks] == list(range(len(chunks))), 'chunk numbers are not 0..n-1'
        parts.append((name, begin, end, attr, [c for _, c in chunks]))
    return size, parts, h


def part_lbas(part):
    name, begin, end, attr, chunks = part
    nblocks = min((end - begin + 8191) // 8192, len(chunks) * 2048)
    return np.concatenate([np.arange(c * 2048, c * 2048 + 2048, dtype=np.uint32) for c in chunks])[:nblocks]


def main():
    raw, cmd = sys.argv[1], sys.argv[2]
    r = load(raw)
    if cmd == 'check':
        import os
        size = os.path.getsize(raw)
        print('size %d bytes = %d records%s' % (size, size // 8225, '' if size == NPAGES * 8225 else '  ** NOT %d **' % NPAGES))
        st = np.asarray(r['st'])
        hist = collections.Counter(st.tolist())
        print('status:', {hex(k): v for k, v in sorted(hist.items())})
        print('bus failures (0xfe): %d;  general errors (bit 0x10): %d' % (
            hist.get(0xfe, 0), int(((st & 0x10) != 0).sum() - hist.get(0xfe, 0))))
        g = good(st)
        ty = np.asarray(r['type'])
        m, nuser, nlive = build_map(r)
        print('written pages: %d;  erased: %d;  retired blocks\' pages (0x45): %d' % (int(g.sum()), hist.get(0x49, 0), hist.get(0x45, 0)))
        print('user pages: %d;  distinct logical blocks: %d (%.2f GiB live)' % (nuser, nlive, nlive * 8192 / 2**30))
        blk = (np.arange(len(st)) >> 8) & 2047
        fmt = g & (blk >= 2) & (blk < 2040)
        t = collections.Counter(ty[fmt].tolist())
        print('page types in blocks 2..2039:', {hex(k): v for k, v in sorted(t.items())})
        return
    if cmd == 'toc':
        st = np.asarray(r['st']); ty = np.asarray(r['type']); f12 = np.asarray(r['f12'])
        full = bad = entries = wrong = 0
        for b in range(BLOCKS):
            t = (3 * BLOCKS + b) * PAGES + 255
            if not good(st[t]) or ty[t] != 0x1c:
                continue
            full += 1
            toc = np.frombuffer(page_data(r, t), dtype='<u4', count=1023)
            # stripe order: index i = page * 4 + die
            i = np.arange(1023)
            where = ((i % 4) * BLOCKS + b) * PAGES + i // 4
            ok = good(st[where]) & (ty[where] == 0)
            n = int((toc[ok] != f12[where][ok]).sum())
            entries += int(ok.sum()); wrong += n
            bad += 1 if n else 0
        print('block groups with a table of contents: %d;  user-page entries compared: %d;  '
              'entries that disagree with the page\'s own record: %d (in %d groups)' % (full, entries, wrong, bad))
        return
    m, nuser, nlive = build_map(r)
    size, parts, h = lwvm(r, m)
    if cmd == 'parts':
        print('LwVM: media %d bytes (%.2f GiB)' % (size, size / 2**30))
        for i, p in enumerate(parts):
            want = part_lbas(p)
            print('  %d %-8s %10.1f MiB  %4d chunks  attributes %#x  blocks without a page: %d of %d' % (
                i, p[0], (p[2] - p[1]) / 2**20, len(p[4]), p[3], int((m[want] == 0xffffffff).sum()), len(want)))
        return
    if cmd in ('part', 'diff'):
        want = part_lbas(parts[int(sys.argv[3])])
        idx = m[want]
        if cmd == 'part':
            import hashlib
            hsh = hashlib.sha256()
            zero = bytes(8192)
            with open(sys.argv[4], 'wb') as f:
                for i in idx.tolist():
                    d = zero if i == 0xffffffff else page_data(r, i)
                    f.write(d); hsh.update(d)
            print('partition %s: %d blocks (%d bytes), %d without a page; sha256 %s' % (
                parts[int(sys.argv[3])][0], len(idx), len(idx) * 8192, int((idx == 0xffffffff).sum()), hsh.hexdigest()))
            return
        old = np.memmap(sys.argv[4], dtype='u1', mode='r')
        n = min(len(idx), len(old) // 8192)
        zero = bytes(8192)
        differ = []
        for k in range(n):
            i = int(idx[k])
            d = zero if i == 0xffffffff else page_data(r, i)
            if d != bytes(old[k * 8192:(k + 1) * 8192]):
                differ.append(k)
        print('blocks compared: %d;  equal: %d;  different: %d (%.1f MiB)' % (n, n - len(differ), len(differ), len(differ) * 8192 / 2**20))
        if differ:
            a = np.array(differ)
            runs = np.split(a, np.nonzero(np.diff(a) != 1)[0] + 1)
            print('in %d runs; the longest: %s' % (len(runs), sorted(((len(x), int(x[0])) for x in runs), reverse=True)[:6]))
        return
    if cmd == 'sample':
        n = int(sys.argv[3])
        st = np.asarray(r['st'])
        w = np.nonzero(good(st))[0]
        pick = w[np.linspace(0, len(w) - 1, n).astype(np.int64)]
        pick.astype('<u4').tofile(sys.argv[4])
        print('%d of %d written pages' % (len(pick), len(w)))
        return
    if cmd == 'compare':
        req = np.fromfile(sys.argv[3], dtype='<u4')
        again = np.memmap(sys.argv[4], dtype=REC, mode='r')
        assert len(again) == len(req), 'the second read has %d records for %d requests' % (len(again), len(req))
        differ = sum(1 for k, w in enumerate(req.tolist()) if again[k].tobytes() != r[w].tobytes())
        print('pages read a second time: %d;  identical to the image, status byte included: %d;  different: %d' % (
            len(req), len(req) - differ, differ))
        return
    sys.exit(__doc__)


if __name__ == '__main__':
    main()
