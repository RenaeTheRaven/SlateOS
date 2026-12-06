#!/usr/bin/env python3
"""Slate OS, Android edition: what is inside an image before it is given away.

    android/scripts/image-scan.py system.sfs [ramdisk.img] [--private FILE] [--keep DIR]

Unpacks the SquashFS image (also as the AOSP build's sparse file) and the
gzipped cpio ramdisk into a scratch
directory and reads every file, and every file inside every APK, JAR, ZIP
and gzip in it, for:

  markers   byte patterns of Apple's and Broadcom's firmware formats.
            Any hit fails the scan.
  names     file names that look like firmware.  Any hit other than the
            README of the GPU data directory fails the scan.
  personal  the building user's name, the computer's name, the e-mail's
            first part, home and development paths, and every line of the
            --private file (Wi-Fi names and the like).  Any hit fails the
            scan.  Private patterns are never printed, only numbered.
  mentions  vendor names that open-source code legitimately contains.
            Listed for a person to look at; they do not fail the scan.

Exit status 0: nothing that fails.  1: something does.  Nothing is written
outside the scratch directory, and nothing is uploaded anywhere.
"""
import gzip, io, os, re, shutil, socket, struct, subprocess, sys, tempfile, zipfile, getpass, hashlib

MARKERS = {
    'Apple IMG4 payload (IM4P)': b'IM4P',
    'Apple IMG3 container': b'3gmI',
    'Apple boot loader': b'iBoot-',
    # a firmware's own version string; AOSP's dhdutil has the same words as a
    # printf format ("FWID 01-%x"), which is code, not firmware
    'Broadcom Wi-Fi firmware (FWID)': re.compile(rb'FWID 01-[0-9a-f]{6}'),
    'Broadcom NVRAM (boardtype=)': b'boardtype=0x',
    'Apple multitouch properties': b'Multitouch ID',
}
MENTIONS = [b'Apple Inc', b'Apple Computer', b'com.apple.', b'Broadcom', b'Imagination Technologies', b'PowerVR']
NAME_HINTS = ('firmware', '.trx', '.mtprops', '.fw', 'nvram', '.hcd', '.im4p', '.img3', 'sgx', '/bcm', '/brcm', '.clm_blob')
NAME_ALLOWED = ('vendor/etc/sgx2d/README',)


def unsparse(src, dst):
    """an Android sparse image (what the AOSP build writes) as the plain image inside it"""
    with open(src, 'rb') as f, open(dst, 'wb') as o:
        magic, major, minor, fhdr, chdr, blk, blocks, chunks, crc = struct.unpack('<IHHHHIIII', f.read(28))
        f.seek(fhdr)
        for _ in range(chunks):
            kind, _r, n, total = struct.unpack('<HHII', f.read(12))
            f.seek(chdr - 12, 1)
            if kind == 0xCAC1:                      # raw
                left = n * blk
                while left:
                    c = f.read(min(left, 1 << 22)); o.write(c); left -= len(c)
            elif kind == 0xCAC2:                    # fill
                o.write(f.read(4) * (n * blk // 4))
            elif kind == 0xCAC3:                    # don't care
                o.seek(n * blk, 1)
            elif kind == 0xCAC4:                    # crc
                f.seek(4, 1)
            else:
                sys.exit('%s: unknown sparse chunk %#x' % (src, kind))
        o.truncate(blocks * blk)


def personal_patterns(private):
    pats = []
    user = getpass.getuser()
    host = socket.gethostname().split('.')[0]
    for label, v in (('user name', user), ('computer name', host), ('home path', '/home/' + user),
                     ('development path', '/mnt/development')):
        if len(v) > 2:
            pats.append((label, v.encode()))
    try:
        mail = subprocess.run(['git', 'config', 'user.email'], capture_output=True, text=True).stdout.strip()
        if '@' in mail and len(mail.split('@')[0]) > 2:
            pats.append(('e-mail, first part', mail.split('@')[0].encode()))
    except OSError:
        pass
    if private:
        for i, line in enumerate(open(private, 'rb').read().splitlines(), 1):
            line = line.strip()
            if len(line) > 2:
                pats.append(('private pattern %d' % i, line))
    return pats


def blobs(path, rel, depth=0):
    """the file itself, and whatever is packed inside it"""
    try:
        data = open(path, 'rb').read()
    except OSError as e:
        yield rel, None, str(e)
        return
    yield from inner(data, rel, depth)


def inner(data, rel, depth):
    yield rel, data, None
    if depth > 2:
        return
    if data[:2] == b'PK':
        try:
            z = zipfile.ZipFile(io.BytesIO(data))
            for n in z.namelist():
                try:
                    yield from inner(z.read(n), rel + '!' + n, depth + 1)
                except Exception as e:      # an entry that does not unpack is reported, not skipped silently
                    yield rel + '!' + n, None, str(e)
        except zipfile.BadZipFile:
            pass
    elif data[:2] == b'\x1f\x8b':
        try:
            yield from inner(gzip.decompress(data), rel + '!gunzip', depth + 1)
        except Exception as e:
            yield rel + '!gunzip', None, str(e)


def main(argv):
    args = [a for a in argv if not a.startswith('--')]
    private = keep = None
    for i, a in enumerate(argv):
        if a == '--private':
            private = argv[i + 1]; args.remove(private)
        if a == '--keep':
            keep = argv[i + 1]; args.remove(keep)
    if not args:
        sys.exit(__doc__)
    work = keep or tempfile.mkdtemp(prefix='slate-image-scan.')
    roots = []
    for img in args:
        d = os.path.join(work, os.path.basename(img) + '.d')
        if os.path.isdir(d):
            shutil.rmtree(d)
        head = open(img, 'rb').read(4)
        sha = hashlib.sha256(open(img, 'rb').read()).hexdigest()
        if head == b'\x3a\xff\x26\xed':
            raw = os.path.join(work, os.path.basename(img) + '.raw')
            unsparse(img, raw)
            img, head = raw, open(raw, 'rb').read(4)
        if head == b'hsqs':
            subprocess.run(['unsquashfs', '-q', '-n', '-no-xattrs', '-d', d, img], stdout=subprocess.DEVNULL,
                           stderr=subprocess.DEVNULL)
        elif head[:2] == b'\x1f\x8b':
            os.makedirs(d)
            subprocess.run('gzip -dc "%s" | cpio -idm --quiet --no-absolute-filenames 2>/dev/null' % os.path.abspath(img),
                           shell=True, cwd=d)
        else:
            sys.exit('%s: neither SquashFS nor a gzipped cpio archive' % img)
        subprocess.run(['chmod', '-R', 'u+rX', d])
        print('%s  sha256 %s' % (os.path.basename(d)[:-2], sha))
        roots.append((os.path.basename(img), d))
    pers = personal_patterns(private)
    hits = {}
    unread = []
    names = []
    nfiles = ninner = 0
    for label, d in roots:
        for dp, dn, fn in os.walk(d):
            for f in fn:
                p = os.path.join(dp, f)
                rel = label + ':' + os.path.relpath(p, d)
                if os.path.islink(p):
                    continue
                if not os.path.isfile(p):
                    continue
                nfiles += 1
                low = rel.lower()
                if any(h in low for h in NAME_HINTS) and not rel.endswith(NAME_ALLOWED):
                    names.append(rel)
                for r, data, err in blobs(p, rel):
                    if data is None:
                        unread.append('%s (%s)' % (r, err))
                        continue
                    ninner += 1
                    for k, pat in MARKERS.items():
                        if (pat.search(data) if hasattr(pat, 'search') else pat in data):
                            hits.setdefault(('marker', k), []).append(r)
                    for k, pat in pers:
                        if pat in data:
                            hits.setdefault(('personal', k), []).append(r)
                    for pat in MENTIONS:
                        if pat in data:
                            hits.setdefault(('mention', pat.decode()), []).append(r)
    print('%d files, %d objects read counting what is packed inside archives' % (nfiles, ninner))
    fail = False

    def show(kind, title, fails):
        nonlocal fail
        print('\n== %s' % title)
        keys = [k for k in hits if k[0] == kind]
        if kind == 'marker':
            keys = [('marker', k) for k in MARKERS]
        if kind == 'personal':
            keys = [('personal', k) for k, _ in pers]
        for k in keys:
            v = hits.get(k, [])
            print('  %-34s %d' % (k[1], len(v)))
            for r in v[:6]:
                print('      ' + r[:150])
            if len(v) > 6:
                print('      ... and %d more' % (len(v) - 6))
            if v and fails:
                fail = True
    show('marker', 'firmware markers (must be 0)', True)
    print('\n== firmware-like file names (must be none)')
    for n in names:
        print('      ' + n)
    print('  %d' % len(names))
    fail = fail or bool(names)
    show('personal', 'personal strings (must be 0)', True)
    show('mention', 'vendor names in open-source code (for a look, not a failure)', False)
    print('\n== could not be read (must be none)')
    for u in unread:
        print('      ' + u[:160])
    print('  %d' % len(unread))
    fail = fail or bool(unread)
    if not keep:
        shutil.rmtree(work, ignore_errors=True)
    print('\nRESULT: %s' % ('FAILED: see above' if fail else 'clean'))
    return 1 if fail else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
