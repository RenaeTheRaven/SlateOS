#!/usr/bin/env python3
"""What the translation layer's own structures look like in a full image of
the iPad 2's flash (`k93image.py` has the format).  Offline only: nothing
here touches the tablet.  STORAGE_ARCHITECTURE.md section 10 has the results.

  k93ftl.py RAW groups     block groups by state: erased, full, partly written
  k93ftl.py RAW rules      do the full user groups follow the rules a writer's
                           model would have to reproduce?
  k93ftl.py RAW context    the context copies, and what was written after the
                           newest one
  k93ftl.py RAW tail       what the last 16 bytes of a page depend on
  k93ftl.py RAW cipher     per partition: do its blocks compress?
"""
import collections
import hashlib
import os
import struct
import sys
import zlib
import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import k93image as K

D, B, P = K.DIES, K.BLOCKS, K.PAGES


def at(die, b, p):
    return (die * B + b) * P + p


def seqs(r):
    q = np.asarray(r['seq'])
    s = np.zeros(len(q), dtype=np.uint64)
    for i in range(6):
        s |= q[:, i].astype(np.uint64) << np.uint64(8 * i)
    return s


def groups(r):
    st = np.asarray(r['st']).reshape(D, B, P)
    good, er = K.good(st), st == 0x49
    kinds = collections.Counter()
    partly = []
    for b in range(B):
        g, e = good[:, b, :], er[:, b, :]
        if e.all():
            kinds['erased on all four dies'] += 1
        elif g.all():
            kinds['full'] += 1
        elif (st[:, b, :] == 0x45).any():
            kinds['with a retired block'] += 1
        elif (g | e).all():
            kinds['partly written'] += 1
            partly.append((b, int(g.sum())))
        else:
            kinds['other'] += 1
    for k, v in kinds.items():
        print('%-26s %5d' % (k, v))
    n = kinds['erased on all four dies']
    print('erased: %d groups = %.1f MiB' % (n, n * 1024 * 8 / 1024))
    print('partly written (group, pages):', partly)
    ty = np.asarray(r['type']).reshape(D, B, P)
    fmt = good.copy()                    # block 0 and blocks 2042.. are not in this format
    fmt[:, :1, :] = False
    fmt[:, 2042:, :] = False
    for t in sorted(set(ty[fmt].tolist())):
        m = fmt & (ty == t)
        print('type %#04x: %8d pages in %d groups' % (t, int(m.sum()), len(set(np.nonzero(m)[1].tolist()))))


def rules(r):
    st, ty, f8, f12 = (np.asarray(r[k]) for k in ('st', 'type', 'f8', 'f12'))
    fl = np.asarray(r['flags'])
    seq = seqs(r)
    good = K.good(st)
    i = np.arange(1024)
    c = collections.Counter()
    for b in range(B):
        where = ((i % 4) * B + b) * P + i // 4          # the order of writing
        t, w = where[1023], where[:1023]
        if not good[where].all() or ty[t] != 0x1c or not (ty[w] == 0).all():
            continue
        s = seq[w].astype(np.int64)
        toc = np.frombuffer(K.page_data(r, int(t)), dtype='<u4')
        c['full user groups'] += 1
        c['counter rises strictly in the order of writing'] += int((np.diff(s) > 0).all())
        c['table of contents = the 1023 logical blocks'] += int((toc[:1023] == f12[w]).all())
        c['its last word is ffffffff'] += int(toc[1023] == 0xffffffff)
        c['table record: counter = first - 1'] += int(int(seq[t]) == int(s[0]) - 1)
        c['table record: second field = last - first + 1'] += int(int(f8[t]) == int(s[-1]) - int(s[0]) + 1)
        c['table record: third field = ffffffff'] += int(f12[t] == 0xffffffff)
        c['user pages with flags other than 0'] += int((fl[w] != 0).sum())
    for k, v in c.items():
        print('%-48s %d' % (k, v))
    m = good & (ty == 0) & (seq < 2**40)
    print('user pages whose second stamp is counter >> 16 (first write, not moved): %d of %d' % (
        int((f8[m] == (seq[m] >> np.uint64(16))).sum()), int(m.sum())))


def context(r):
    st, ty = np.asarray(r['st']), np.asarray(r['type'])
    cx = []
    for i in np.nonzero(K.good(st) & (ty == 0x1f))[0].tolist():
        if bytes(r['d0'][i][:4]) == b'CX01':
            cx.append((int.from_bytes(bytes(r['seq'][i]), 'little'), (i >> 8) & 2047, struct.unpack_from('<12I', K.page_data(r, i))))
    cx.sort()
    print('context copies: %d, in groups %s' % (len(cx), sorted(set(c[1] for c in cx))))
    for c in cx[-3:]:
        print('  copy %#x in group %d: %s' % (c[0], c[1], ' '.join('%x' % x for x in c[2])))
    w = cx[-1][2][4]
    seq = seqs(r)
    other = K.good(st) & (ty != 0x1f) & (seq < 2**40) & ((np.arange(len(st)) >> 8) % B >= 9) & ((np.arange(len(st)) >> 8) % B < 2036)
    newest = int(seq[other].max())
    print('newest context: counter %#x;  newest page that is not a context: %#x;  written after the context: %d' % (
        w, newest, int((seq[other] > w).sum())))
    d = np.diff([c[2][4] for c in cx])
    print('writes between context copies: least %d, median %d, most %d' % (d.min(), int(np.median(d)), d.max()))


def tail(r):
    st = np.asarray(r['st'])
    samp = np.nonzero(st == 0x40)[0][::251]
    by = collections.defaultdict(list)
    for i in samp.tolist():
        by[hashlib.md5(K.page_data(r, i)).digest()].append(i)
    same = sorted((v for v in by.values() if len(v) > 1), key=len, reverse=True)
    print('pages sampled: %d;  sets with identical data: %d' % (len(samp), len(same)))
    for v in same[:2]:
        print('  %d pages with the same data; their last 16 bytes:' % len(v))
        for i in v[:5]:
            print('    die %d block %4d page %3d  %s' % (i >> 19, (i >> 8) & 2047, i & 255, bytes(r['tail'][i]).hex()))
    t = collections.Counter(bytes(x).hex() for x in np.asarray(r['tail'])[samp])
    print('distinct values in the sample: %d of %d;  the commonest occurs %d times' % (len(t), len(samp), t.most_common(1)[0][1]))


def cipher(r):
    m, _, _ = K.build_map(r)
    _, parts, _ = K.lwvm(r, m)
    for p in parts:
        idx = m[K.part_lbas(p)]
        have = idx != 0xffffffff
        pick = np.nonzero(have)[0][::max(1, int(have.sum()) // 400)]
        ratio = np.array([len(zlib.compress(K.page_data(r, int(idx[k])))) / 8192 for k in pick.tolist()])
        b0 = K.page_data(r, int(idx[0]))[1024:1026] if have[0] else b''
        print('%-7s %8d blocks, %8d with a page (%.2f GiB);  volume signature %r;  of %d sampled blocks %d do not compress' % (
            p[0], len(idx), int(have.sum()), have.sum() * 8192 / 2**30, b0, len(ratio), int((ratio > 0.98).sum())))


def main():
    if len(sys.argv) != 3 or sys.argv[2] not in ('groups', 'rules', 'context', 'tail', 'cipher'):
        sys.exit(__doc__)
    globals()[sys.argv[2]](K.load(sys.argv[1]))


if __name__ == '__main__':
    main()
