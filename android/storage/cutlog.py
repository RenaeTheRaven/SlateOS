#!/usr/bin/env python3
"""Power cuts on a simulated disk, for the file system that will hold
Android's /data.  Synthetic data only; nothing here goes near the iPad.

The emulator logs every write and flush its guest sends to the data disk
(android/qemu/run.sh, DATALOG=1).  From that log this tool rebuilds the
disk as a power cut at any moment would have left it, runs the repair the
tablet would run at its next start (e2fsck -p), and checks what is on it.

  cutlog.py gen DIR [--files N] [--ops M] [--seed S]
        a synthetic workload: DIR/src/<file>.<version>, DIR/ops
  cutlog.py info LOG
        what the log holds
  cutlog.py image BASE LOG ENTRY OUT
        the disk as it was after ENTRY log entries (every write kept)
  cutlog.py check BASE LOG --gen DIR | --apk PACKAGE=FILE ...
                  [--model ordered|volatile] [--cuts N] [--first E] [--last E]
                  [--seed S] [--work DIR] [--keep-failures DIR]
        BASE: the disk image as it was before the run.  For N cuts spread
        over the log: the disk at that cut, repaired, compared with what
        the workload had been told was safely written.

Two models of the disk at a cut:
  ordered    every write sent before the cut is on the disk
  volatile   only writes sent before the last completed flush are certain;
             of the later ones any subset may be missing (a write cache
             that lost power).  This is the honest one.

What "correct" means for the synthetic workload (the oracle).  The workload
is a fixed list of operations, each made durable (fsync of the file, rename,
fsync of the directory) before one line is added to a manifest, itself
fsynced.  After a cut and repair:
  - the manifest is a prefix of the expected one (m whole lines);
  - every file is exactly as after m operations, or -- for the one file
    operation m was working on -- as after m + 1;
  - no file holds anything but a complete version of itself.
"""
import argparse
import hashlib
import os
import random
import shutil
import struct
import subprocess
import sys

SECT = 512
FLUSH, FUA, DISCARD, MARK = 1, 2, 4, 8


# ------------------------------------------------------------ the workload ---

def content(seed, i, v):
    n = 1024 + int.from_bytes(hashlib.sha256(b'len %d %d' % (seed, i)).digest()[:4], 'little') % (200 * 1024)
    return hashlib.shake_256(b'data %d %d %d' % (seed, i, v)).digest(n)


def make_ops(seed, files, ops):
    rnd = random.Random(seed)
    out = [('W', i, 0) for i in range(files)]
    ver = {i: 0 for i in range(files)}
    alive = set(range(files))
    for _ in range(ops):
        if alive and rnd.random() < 0.12 and len(alive) > files // 2:
            i = rnd.choice(sorted(alive))
            alive.discard(i)
            out.append(('D', i, ver[i]))
        else:
            i = rnd.randrange(files)
            ver[i] += 1
            alive.add(i)
            out.append(('W', i, ver[i]))
    return out


def cmd_gen(a):
    ops = make_ops(a.seed, a.files, a.ops)
    src = os.path.join(a.dir, 'src')
    os.makedirs(src, exist_ok=True)
    total = 0
    for op, i, v in ops:
        if op == 'W':
            d = content(a.seed, i, v)
            total += len(d)
            with open(os.path.join(src, '%d.%d' % (i, v)), 'wb') as f:
                f.write(d)
    with open(os.path.join(a.dir, 'ops'), 'w') as f:
        for op, i, v in ops:
            f.write('%s %d %d\n' % (op, i, v))
    with open(os.path.join(a.dir, 'params'), 'w') as f:
        f.write('%d %d %d\n' % (a.seed, a.files, a.ops))
    print('%d operations on %d files, %.1f MiB of content' % (len(ops), a.files, total / 2**20))


def load_gen(d):
    seed, files, ops = map(int, open(os.path.join(d, 'params')).read().split())
    return seed, make_ops(seed, files, ops)


def state_after(ops, m):
    s = {}
    for op, i, v in ops[:m]:
        if op == 'W':
            s[i] = v
        else:
            s.pop(i, None)
    return s


def oracle(tree, seed, ops, hashes):
    """tree: the recovered /t directory.  Returns (m, None) or (m, 'what is wrong')."""
    mpath = os.path.join(tree, 'manifest')
    if not os.path.exists(mpath):
        lines = []
    else:
        raw = open(mpath, 'rb').read()
        lines = raw.split(b'\n')
        tail = lines.pop()                     # after the last newline: empty, or a torn line
        want = b''.join(b'%s %d %d\n' % (op.encode(), i, v) for op, i, v in ops)
        whole = b''.join(l + b'\n' for l in lines)
        if not want.startswith(whole):
            return len(lines), 'the manifest is not a prefix of the expected one'
        if tail and not want[len(whole):].startswith(tail):
            return len(lines), 'the manifest ends in bytes that were never written'
    m = len(lines)
    before = state_after(ops, m)
    nxt = ops[m] if m < len(ops) else None
    fdir = os.path.join(tree, 'f')
    found = {}
    if os.path.isdir(fdir):
        for name in os.listdir(fdir):
            if name.endswith('.tmp'):
                continue                       # a file being written: may be anything
            h = hashlib.sha256(open(os.path.join(fdir, name), 'rb').read()).hexdigest()
            i = int(name)
            v = hashes.get((i, h))
            if v is None:
                return m, 'file %d holds no complete version of itself' % i
            found[i] = v
    for i in set(before) | set(found):
        ok = found.get(i) == before.get(i)
        if not ok and nxt and nxt[1] == i:     # the operation in flight
            after = state_after(ops, m + 1)
            ok = found.get(i) == after.get(i)
        if not ok:
            return m, 'file %d is %s, the manifest promises %s' % (
                i, 'absent' if i not in found else 'version %d' % found[i],
                'absent' if i not in before else 'version %d' % before[i])
    return m, None


# ------------------------------------------------------------------ the log ---

def parse(path):
    """[(flags, sector, nsect, offset of the data in the log or None)]"""
    out = []
    with open(path, 'rb') as f:
        pos = SECT                              # sector 0 is the log's superblock
        while True:
            f.seek(pos)
            h = f.read(32)
            if len(h) < 32:
                break
            sector, nsect, flags, dlen = struct.unpack('<4Q', h)
            if (flags & ~(FLUSH | FUA | DISCARD | MARK | 16)) or (not flags and not nsect):
                break
            pos += SECT
            if flags & MARK:
                pos += (dlen + SECT - 1) // SECT * SECT
                out.append((flags, sector, nsect, None))
            elif flags & DISCARD or (flags & FLUSH and not nsect):
                out.append((flags, sector, nsect, None))
            else:
                out.append((flags, sector, nsect, pos))
                pos += nsect * SECT
    return out


def cmd_info(a):
    e = parse(a.log)
    w = [x for x in e if x[3] is not None]
    print('entries %d: writes %d (%.1f MiB, %d with FUA), flushes %d, discards %d' % (
        len(e), len(w), sum(x[2] for x in w) * SECT / 2**20, sum(1 for x in w if x[0] & FUA),
        sum(1 for x in e if x[0] & FLUSH), sum(1 for x in e if x[0] & DISCARD)))
    gaps, last = [], 0
    for k, x in enumerate(e):
        if x[0] & FLUSH:
            gaps.append(sum(1 for y in e[last:k] if y[3] is not None))
            last = k
    if gaps:
        gaps.sort()
        print('writes between flushes: median %d, most %d' % (gaps[len(gaps) // 2], gaps[-1]))


def apply(img, log, entry):
    flags, sector, nsect, off = entry
    if flags & DISCARD:
        return                                  # contents after a discard are undefined: left as they were
    log.seek(off)
    img.seek(sector * SECT)
    img.write(log.read(nsect * SECT))


def cmd_image(a):
    e = parse(a.log)
    shutil.copyfile(a.base, a.out)
    with open(a.log, 'rb') as log, open(a.out, 'r+b') as img:
        for x in e[:a.entry]:
            if x[3] is not None:
                apply(img, log, x)
    print('%s: the disk after %d of %d log entries, every write kept' % (a.out, min(a.entry, len(e)), len(e)))


def cmd_count(a):
    e = parse(a.log)
    print(len(e), sum(x[2] for x in e if x[3] is not None) * SECT)


# ------------------------------------------------- Android's own promises ---

STATS = {'full': 0, 'schema-only': 0}


def android_oracle(tree, apks):
    """tree: the recovered /data (system, app, ...).  apks: {package: sha256 of its APK}.
    Returns (number of the test packages installed, None) or (n, what is wrong)."""
    import glob
    import xml.etree.ElementTree as ET
    sysd = os.path.join(tree, 'system')
    if not os.path.isdir(sysd):
        return 0, None                          # before Android's first start got that far
    # Android replaces these files through a backup copy: the backup wins if it is there
    def atomic(path, backup):
        b = os.path.join(sysd, backup)
        f = os.path.join(sysd, path)
        use = b if os.path.exists(b) else f
        if not os.path.exists(use):
            return None, None
        try:
            return use, ET.parse(use).getroot()
        except ET.ParseError as x:
            return use, x
    use, root = atomic('packages.xml', 'packages-backup.xml')
    installed = 0
    if use is not None:
        if isinstance(root, Exception):
            return 0, '%s is not whole XML (%s)' % (os.path.basename(use), root)
        for p in root.iter('package'):
            name, code = p.get('name'), p.get('codePath') or ''
            if name in apks:
                installed += 1
                apk = os.path.join(tree, os.path.relpath(code, '/data'), 'base.apk')
                if not os.path.exists(apk):
                    return installed, '%s is registered at %s but its APK is not there' % (name, code)
                if hashlib.sha256(open(apk, 'rb').read()).hexdigest() != apks[name]:
                    return installed, '%s is registered but its APK is not the file that was installed' % name
    for f in glob.glob(os.path.join(sysd, 'users', '0', 'settings_*.xml')):
        try:
            ET.parse(f)
        except ET.ParseError as x:
            if not os.path.exists(f + '.bak') and not os.path.exists(f[:-4] + '.xml.bak'):
                return installed, '%s is not whole XML (%s)' % (os.path.basename(f), x)
    for db in glob.glob(os.path.join(tree, '**', '*.db'), recursive=True):
        rc, out = run(['sqlite3', db, 'pragma integrity_check;'])
        if 'no such collation sequence' in out:
            # Android's own sort orders are not in this computer's sqlite: the
            # full check cannot run.  The file header and the schema still can.
            rc, out = run(['sqlite3', db, 'select count(*) from sqlite_master;'])
            if not out.strip().isdigit():
                return installed, 'database %s (schema only): %s' % (os.path.relpath(db, tree), out.strip()[:100])
            STATS['schema-only'] += 1
            continue
        if out.strip().splitlines()[-1:] != ['ok']:
            return installed, 'database %s: %s' % (os.path.relpath(db, tree), out.strip()[:100])
        STATS['full'] += 1
    return installed, None


def run(cmd):
    p = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    return p.returncode, p.stdout.decode('utf-8', 'replace')


# ------------------------------------------- a container in listed ranges ---
# check --ranges FILE: the logged disk is a volume of which only the listed
# ranges ("START SECTORS" lines, in the container's order) are ours.  The
# first --header-sectors of the container hold the session marker; the file
# system is the rest.  Three more things are then checked at every cut: no
# write ever went outside the ranges, the bytes outside them are the base
# image's, and a marker that says "clean" is on a file system that needs no
# repair.

def load_ranges(path):
    return [tuple(int(x) for x in l.split()[:2]) for l in open(path) if l.strip() and not l.startswith('#')]


def inside(ranges, sector, nsect):
    return any(s <= sector and sector + nsect <= s + n for s, n in ranges)


def extract(vol, ranges, skip, out):
    """the container without its first `skip` sectors, as one image"""
    with open(vol, 'rb') as v, open(out, 'wb') as o:
        for s, n in ranges:
            if skip >= n:
                skip -= n
                continue
            v.seek((s + skip) * SECT)
            left = (n - skip) * SECT
            skip = 0
            while left:
                c = v.read(min(left, 1 << 22))
                o.write(c)
                left -= len(c)


def marker(vol, ranges):
    with open(vol, 'rb') as v:
        v.seek(ranges[0][0] * SECT)
        m = v.read(SECT).split(b'\n')[0].decode('ascii', 'replace')
    f = dict(x.split('=', 1) for x in m.split() if '=' in x)
    return f.get('state') if m.startswith('SLATE-CONTAINER v1 ') else None


def outside_hash(vol, ranges):
    h = hashlib.sha256()
    size = os.path.getsize(vol)
    pos = 0
    with open(vol, 'rb') as v:
        for s, n in sorted(ranges) + [(size // SECT, 0)]:
            v.seek(pos)
            left = s * SECT - pos
            while left > 0:
                c = v.read(min(left, 1 << 22))
                h.update(c)
                left -= len(c)
            pos = (s + n) * SECT
    return h.hexdigest()


def cmd_check(a):
    ops, apks = [], {}
    if a.gen:
        seed, ops = load_gen(a.gen)
        hashes = {}
        for op, i, v in ops:
            if op == 'W':
                hashes[(i, hashlib.sha256(content(seed, i, v)).hexdigest())] = v
    else:
        for spec in a.apk:
            name, path = spec.split('=', 1)
            apks[name] = hashlib.sha256(open(path, 'rb').read()).hexdigest()
    e = parse(a.log)
    n = len(e)
    if n == 0:
        sys.exit('the log is empty')
    ranges = load_ranges(a.ranges) if a.ranges else None
    if ranges:
        stray = [x for x in e if (x[3] is not None or x[0] & DISCARD) and not inside(ranges, x[1], x[2])]
        print('container: %d ranges, %.1f MiB; header %d sectors; writes and discards outside the ranges: %d of %d' % (
            len(ranges), sum(n for _, n in ranges) * SECT / 2**20, a.header_sectors, len(stray),
            sum(1 for x in e if x[3] is not None or x[0] & DISCARD)))
        base_outside = outside_hash(a.base, ranges)
    lo, hi = max(1, a.first or 1), min(n, a.last or n)
    rnd = random.Random(a.seed)
    cuts = sorted(set([hi] + [rnd.randrange(lo, hi + 1) for _ in range(a.cuts - 1)]))
    work = a.work or os.path.join('/dev/shm', 'cutlog-%d' % os.getpid())
    os.makedirs(work, exist_ok=True)
    durable = os.path.join(work, 'durable.img')
    test = os.path.join(work, 'test.img')
    shutil.copyfile(a.base, durable)
    done = 0                                    # entries applied to the durable image
    res = {'cuts': 0, 'bad': 0, 'fsck_rc': {}, 'm': [], 'dropped': 0, 'journal': 0, 'marker': {}}
    failures = []
    with open(a.log, 'rb') as log:
        for k in cuts:
            if a.model == 'ordered':
                upto = k
            else:                               # certain: everything up to the last flush before the cut
                fl = [j for j in range(done, k) if e[j][0] & FLUSH]
                upto = fl[-1] + 1 if fl else done
            with open(durable, 'r+b') as img:
                for j in range(done, upto):
                    if e[j][3] is not None or e[j][0] & DISCARD:
                        apply(img, log, e[j])
            done = max(done, upto)
            run(['cp', '--sparse=always', durable, test])
            dropped = 0
            with open(test, 'r+b') as img:
                for j in range(done, k):
                    if e[j][3] is None:
                        continue
                    if a.model == 'volatile' and not (e[j][0] & FUA) and rnd.random() < a.drop:
                        dropped += 1
                        continue
                    apply(img, log, e[j])
            vol, pre = test, None
            if ranges:
                state = marker(vol, ranges)
                res['marker'][state] = res['marker'].get(state, 0) + 1
                if state not in ('clean', 'dirty'):
                    pre = 'the session marker cannot be read'
                elif outside_hash(vol, ranges) != base_outside:
                    pre = 'bytes outside the ranges differ from the base image'
                test = os.path.join(work, 'fs.img')
                extract(vol, ranges, a.header_sectors, test)
                if pre is None and state == 'clean' and run(['e2fsck', '-fn', test])[0] != 0:
                    pre = 'the marker says clean and the file system needs repair'
            rc, out = run(['e2fsck', '-p', test])
            res['fsck_rc'][rc] = res['fsck_rc'].get(rc, 0) + 1
            res['journal'] += 'recovering journal' in out
            why = pre
            if why:
                pass
            elif rc >= 4:
                why = 'e2fsck -p could not repair it (exit %d): %s' % (rc, out.strip().splitlines()[-1][:120] if out.strip() else '')
            else:
                rc2, out2 = run(['e2fsck', '-fn', test])
                if rc2 != 0:
                    why = 'still inconsistent after the repair (e2fsck -fn exit %d)' % rc2
            m = -1
            if why is None:
                tree = os.path.join(work, 'tree')
                shutil.rmtree(tree, ignore_errors=True)
                os.makedirs(tree)
                if a.gen:
                    run(['debugfs', '-R', 'rdump /t %s' % tree, test])
                    m, why = oracle(os.path.join(tree, 't'), seed, ops, hashes)
                else:
                    for d in ('system', 'system_de', 'system_ce', 'app', 'misc'):
                        run(['debugfs', '-R', 'rdump /%s %s' % (d, tree), test])
                    for d in a.data_dir:
                        os.makedirs(os.path.join(tree, 'data'), exist_ok=True)
                        run(['debugfs', '-R', 'rdump /data/%s %s' % (d, os.path.join(tree, 'data')), test])
                    run(['chmod', '-R', 'u+rwX', tree])
                    m, why = android_oracle(tree, apks)
            res['cuts'] += 1
            res['dropped'] += dropped
            res['m'].append(m)
            if why:
                res['bad'] += 1
                failures.append((k, dropped, why))
                if a.keep_failures and len(failures) <= 3:
                    os.makedirs(a.keep_failures, exist_ok=True)
                    run(['cp', '--sparse=always', test, os.path.join(a.keep_failures, 'cut-%d.img' % k)])
            test = vol
    shutil.rmtree(work, ignore_errors=True)
    ms = [m for m in res['m'] if m >= 0]
    print('model %s: %d cuts in log entries %d..%d of %d; unflushed writes dropped in all: %d' % (a.model, res['cuts'], lo, hi, n, res['dropped']))
    print('  repair (e2fsck -p) exit codes: %s;  journal replayed in %d' % (
        ', '.join('%d: %d' % kv for kv in sorted(res['fsck_rc'].items())), res['journal']))
    if ranges:
        print('  session marker at the cut: %s' % ', '.join('%s: %d' % (k, v) for k, v in sorted(res['marker'].items(), key=str)))
    if ms and a.gen:
        print('  operations the recovered manifest vouches for: %d .. %d of %d' % (min(ms), max(ms), len(ops)))
    elif ms:
        import collections
        print('  test packages registered after the cut (count: cuts): %s' % dict(sorted(collections.Counter(ms).items())))
    if not a.gen:
        print('  databases checked: %d in full, %d header and schema only (Android-only sort orders)' % (STATS['full'], STATS['schema-only']))
    print('  cuts where the disk was wrong: %d' % res['bad'])
    for k, dropped, why in failures[:8]:
        print('    cut after entry %d (%d writes dropped): %s' % (k, dropped, why))
    sys.exit(1 if res['bad'] else 0)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = p.add_subparsers(dest='cmd', required=True)
    g = sub.add_parser('gen')
    g.add_argument('dir')
    g.add_argument('--files', type=int, default=120)
    g.add_argument('--ops', type=int, default=300)
    g.add_argument('--seed', type=int, default=1)
    g.set_defaults(fn=cmd_gen)
    i = sub.add_parser('info')
    i.add_argument('log')
    i.set_defaults(fn=cmd_info)
    c = sub.add_parser('check')
    c.add_argument('base')
    c.add_argument('log')
    c.add_argument('--gen', help='the synthetic workload (the oracle is its manifest)')
    c.add_argument('--apk', action='append', default=[], help='PACKAGE=FILE: the oracle is Android\'s own records')
    c.add_argument('--data-dir', action='append', default=[], help='a /data/data directory whose databases to check too')
    c.add_argument('--first', type=int, help='cuts from this log entry')
    c.add_argument('--last', type=int, help='cuts up to this log entry')
    c.add_argument('--model', choices=('ordered', 'volatile'), default='volatile')
    c.add_argument('--cuts', type=int, default=300)
    c.add_argument('--drop', type=float, default=0.5)
    c.add_argument('--seed', type=int, default=1)
    c.add_argument('--work')
    c.add_argument('--keep-failures')
    c.add_argument('--ranges', help='the disk is a volume; only these ranges (START SECTORS lines) are the container')
    c.add_argument('--header-sectors', type=int, default=0, help='sectors at the start of the container that hold the session marker')
    c.set_defaults(fn=cmd_check)
    n = sub.add_parser('count')
    n.add_argument('log')
    n.set_defaults(fn=cmd_count)
    m = sub.add_parser('image')
    m.add_argument('base')
    m.add_argument('log')
    m.add_argument('entry', type=int)
    m.add_argument('out')
    m.set_defaults(fn=cmd_image)
    a = p.parse_args()
    a.fn(a)


if __name__ == '__main__':
    main()
