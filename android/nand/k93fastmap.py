#!/usr/bin/env python3
"""Check, against a full scan, the quick way to build the map of logical
blocks: from the tables of contents (one page a block group) instead of
every page's metadata.

  k93fastmap.py META.bin TOC-PAGES.bin TOC.req

META.bin: k93scan meta (the truth); TOC-PAGES.bin: k93scan raw < TOC.req.
Prints what the quick way would have to read, and whether its map equals
the full scan's.
"""
import sys
import numpy as np

REC = np.dtype([('die', 'u1'), ('st', 'u1'), ('blk', '<u2'), ('pg', 'u1'), ('pad', 'u1', 3),
                ('type', 'u1'), ('flags', 'u1'), ('seq', 'u1', 6), ('f8', '<u4'), ('f12', '<u4')])
r = np.fromfile(sys.argv[1], dtype=REC)
seq = np.zeros(len(r), dtype=np.uint64)
for i in range(6):
    seq |= r['seq'][:, i].astype(np.uint64) << np.uint64(8 * i)
where = (r['die'].astype(np.int64) * 2048 + r['blk']) * 256 + r['pg']
user = (r['st'] == 0x40) & (r['type'] == 0) & (r['f12'] < 2**21)

# the truth: the highest sequence of each logical block
idx = np.nonzero(user)[0]
o = np.lexsort((seq[idx], r['f12'][idx]))
idx = idx[o]
last = np.ones(len(idx), dtype=bool)
last[:-1] = r['f12'][idx][1:] != r['f12'][idx][:-1]
truth = dict(zip(r['f12'][idx[last]].tolist(), where[idx[last]].tolist()))

# what a quick mount reads
req = np.fromfile(sys.argv[3], dtype='<u4')
raw = np.fromfile(sys.argv[2], dtype='u1').reshape(len(req), 8225)
assert (raw[:, 0] == 0x40).all()
seq_at = dict(zip(where[user].tolist(), seq[user].tolist()))
lba_at = dict(zip(where[user].tolist(), r['f12'][user].tolist()))
groups = []          # (first sequence, last sequence, block, [logical block of entry i])
tocblocks = set()
for w, pg in zip(req.tolist(), raw):
    blk = w >> 8 & 2047
    tocblocks.add(blk)
    d = np.concatenate([pg[1:1025], pg[1041:8209]])
    toc = np.frombuffer(d.tobytes(), dtype='<u4')[:1023]
    first = seq_at[blk * 256]                          # die 0, page 0: one metadata read
    lastseq = seq_at[(2 * 2048 + blk) * 256 + 255]     # die 2, page 255 (the last entry): one more
    groups.append((first, lastseq, blk, toc))
    # the table against the pages' own metadata
    for i in (0, 1, 511, 1022):
        die, page = i & 3, i >> 2
        assert lba_at.get((die * 2048 + blk) * 256 + page, 0xffffffff) == toc[i] or toc[i] >= 2**21, (blk, i)
# open groups: their pages have to be read one by one
openpages = [(seq[i], where[i], r['f12'][i]) for i in np.nonzero(user)[0] if int(r['blk'][i]) not in tocblocks]
print('groups with a table: %d; pages in groups without one: %d' % (len(groups), len(openpages)))

# is the first sequence of a group enough to order two groups?
groups.sort(key=lambda g: g[0])
overlap = sum(1 for a, b in zip(groups, groups[1:]) if b[0] < a[1])
print('neighbouring groups (by first sequence) whose sequence ranges overlap: %d' % overlap)

# the quick map: groups in order of their first sequence, entries in order;
# where two overlapping groups both hold a logical block, the pages' own
# sequences decide (two metadata reads)
best = {}            # logical block -> (group number, entry, where)
extra = 0
for gi, (first, lastseq, blk, toc) in enumerate(groups):
    for i, l in enumerate(toc.tolist()):
        if l >= 2**21:
            continue
        w = ((i & 3) * 2048 + blk) * 256 + (i >> 2)
        old = best.get(l)
        if old is not None and old[0] != gi and groups[old[0]][1] > first:
            extra += 2
            if seq_at[old[2]] > seq_at[w]:
                continue
        best[l] = (gi, i, w)
quick = {l: v[2] for l, v in best.items()}
for s, w, l in sorted(openpages):
    old = quick.get(int(l))
    if old is None or seq_at[old] < s:
        quick[int(l)] = int(w)
    extra += 1
print('extra metadata reads to settle overlaps and open groups: %d' % extra)
same = sum(1 for l, w in truth.items() if quick.get(l) == w)
print('logical blocks: %d in the full scan, %d in the quick map, %d the same place' % (len(truth), len(quick), same))
print('pages a quick mount reads: %d whole, %d metadata only' % (len(groups), 8192 + len(groups) + extra))
