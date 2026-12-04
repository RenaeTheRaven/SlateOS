#!/usr/bin/env python3
"""slim.py FULL_TREE SLIM_TREE [OVERRIDE_TREE...] -- the web runtime cut to what it runs.

The full tree (web-runtime.sh build: Alpine's packages as they come) is
458 MB, most of it never loaded: Mesa's llvmpipe and its LLVM (170 MB) for a
browser that runs with GL off, encoders, Xorg drivers for other hardware,
hundreds of GStreamer plugins.  The slim tree is the ELF closure of what
Slate OS starts (ROOTS) and what those load by name at run time (MODULES),
plus the data files they read (DATA), and nothing else.

An override tree's files take the place of the full tree's: the minimal
FFmpeg (ffmpeg-min.sh) and the GL stubs (stubgl.py).

Every NEEDED library has to resolve inside the slim tree, or this fails:
a missing library is found here, not on the iPad.
"""
import fnmatch
import os
import shutil
import struct
import sys

ROOTS = [
    'usr/local/bin/slate-web', 'usr/local/bin/slate-runas',
    'usr/libexec/webkit2gtk-4.1/WebKitWebProcess',
    'usr/libexec/webkit2gtk-4.1/WebKitNetworkProcess',
    'usr/libexec/Xorg', 'usr/bin/Xorg', 'usr/bin/svkbd-mobile-intl',
    'bin/busybox', 'bin/sh', 'usr/bin/env',   # sh: /usr/bin/Xorg is a script, and Xorg runs xkbcomp through it
    'usr/bin/xkbcomp',                 # Xorg runs it for the keymap
]
# loaded with dlopen, so no NEEDED names them
MODULES = [
    'usr/lib/webkit2gtk-4.1/injected-bundle/*.so',
    'usr/lib/gio/modules/libgiognutls.so',             # TLS for libsoup
    'usr/lib/gdk-pixbuf-2.0/2.10.0/loaders/*.so',
    'usr/lib/xorg/modules/drivers/fbdev_drv.so',
    'usr/lib/xorg/modules/input/evdev_drv.so',
    'usr/lib/xorg/modules/libfbdevhw.so',
    'usr/lib/xorg/modules/libshadow.so',
    'usr/lib/xorg/modules/libshadowfb.so',
    'usr/lib/xorg/modules/libwfb.so',
    'usr/libexec/gstreamer-1.0/gst-plugin-scanner',
]
# GStreamer: what WebKit's players build (MSE and progressive), H.264 and
# AAC/Opus/MP3 decoding in software, ALSA out.  No VP8/VP9/AV1: the
# iPad 2 cannot decode them in real time, and without them a site's
# player is told so (slate-web's media capabilities) and sends H.264.
MODULES += ['usr/lib/gstreamer-1.0/libgst' + p + '.so' for p in (
        'coreelements', 'typefindfunctions', 'playback', 'app', 'isomp4',
        'matroska', 'audioconvert', 'audioresample', 'volume', 'alsa',
        'libav', 'videoconvertscale', 'autodetect', 'audioparsers',
        'videoparsersbad', 'opus', 'id3demux', 'videofilter', 'audiorate',
        'videorate', 'pbtypes', 'rawparse', 'mpg123', 'wavparse',
        'deinterlace', 'subparse',
    )]
DATA = [
    'etc/**', 'usr/share/X11/xkb/**',
    # sans, serif and mono, each upright and bold (italics are synthesised)
    'usr/share/fonts/dejavu/DejaVuSans.ttf', 'usr/share/fonts/dejavu/DejaVuSans-Bold.ttf',
    'usr/share/fonts/dejavu/DejaVuSerif.ttf', 'usr/share/fonts/dejavu/DejaVuSerif-Bold.ttf',
    'usr/share/fonts/dejavu/DejaVuSansMono.ttf', 'usr/share/fonts/dejavu/DejaVuSansMono-Bold.ttf',
    'usr/share/fontconfig/**',
    'usr/share/mime/mime.cache', 'usr/share/mime/globs2', 'usr/share/mime/magic',
    'usr/share/mime/aliases', 'usr/share/mime/subclasses', 'usr/share/mime/types',
    'usr/share/glib-2.0/schemas/gschemas.compiled', 'usr/share/icu/**',
    'usr/share/hwdata/pnp.ids', 'usr/share/svkbd/**', 'usr/lib/gio/modules/giomodule.cache',
    'usr/lib/gdk-pixbuf-2.0/2.10.0/loaders.cache', 'usr/share/ca-certificates/**',
    'usr/share/gtk-3.0/**', 'usr/share/themes/Default/**', 'usr/share/locale/locale.alias',
    'app.conf', 'lib/apk/db/installed', 'usr/lib/xorg/protocol.txt', 'usr/share/X11/XErrorDB',
    'usr/share/alsa/**',                 # alsa-lib's configuration: without it, no sound device
]
# Mesa's libEGL and libGL link llvmpipe (libgallium, LLVM: 170 MB).  The
# browser runs with GL off, so these two are stubs (stubgl.py): every symbol
# the real ones export, each failing as a library with no display would.
#
# libaom is AV1's encoder and a fallback decoder, linked by libavif, which
# decodes with dav1d and never encodes in a browser: a stub too.
STUBS = ['libEGL.so.1', 'libGL.so.1', 'libaom.so.3']      # built into an override tree
# never into the slim tree, whatever needs it
DROP = ['*/libLLVM*', '*/libgallium*', 'usr/lib/dri/*', 'usr/lib/gbm/*', 'usr/lib/libvulkan_*', 'usr/share/vulkan/*',
        'etc/X11/xorg.conf.d/*', 'usr/share/X11/xkb/compiled/*']
# directories that exist only to have RAM or the host bound over them
MOUNTS = ['dev', 'dev/pts', 'proc', 'sys', 'tmp', 'var/tmp', 'run', 'var/lib/xkb', 'home',
          'etc/X11/xorg.conf.d']


# empty files for Slate OS's own to be bound over (slate-web-session): a
# read-only image cannot grow a file at run time
PLACEHOLDERS = ['etc/asound.conf']


def elf_info(path):
    """(NEEDED, RUNPATH) of an ELF32 little-endian file, or None"""
    try:
        with open(path, 'rb') as f:
            d = f.read()
    except OSError:
        return None
    if d[:4] != b'\x7fELF' or d[4] != 1:
        return None
    shoff, = struct.unpack_from('<I', d, 0x20)
    shentsize, shnum = struct.unpack_from('<HH', d, 0x2E)
    secs = [struct.unpack_from('<IIIIIIIIII', d, shoff + i * shentsize) for i in range(shnum)]
    dyn = [s for s in secs if s[1] == 6]       # SHT_DYNAMIC
    if not dyn:
        return [], []
    s = dyn[0]
    strtab = secs[s[6]]                        # sh_link
    def name(off):
        o = strtab[4] + off
        return d[o:d.index(b'\0', o)].decode()
    needed, runpath = [], []
    for o in range(s[4], s[4] + s[5], 8):
        tag, val = struct.unpack_from('<iI', d, o)
        if tag == 0:
            break
        if tag == 1:
            needed.append(name(val))
        elif tag in (15, 29):
            runpath += name(val).split(':')
    return needed, runpath


def main(full, slim, overrides):
    full = os.path.abspath(full)
    def at(rel):
        """where rel comes from: an override tree first, then the full tree"""
        for o in overrides:
            if os.path.lexists(os.path.join(o, rel)):
                return os.path.join(o, rel)
        return os.path.join(full, rel)
    def real(rel):
        """rel resolved inside the tree (symlinks are relative to it)"""
        p = rel
        for _ in range(40):
            fp = at(p)
            if not os.path.islink(fp):
                return p
            t = os.readlink(fp)
            p = os.path.normpath(t.lstrip('/') if t.startswith('/') else os.path.join(os.path.dirname(p), t))
        return p

    keep = set()
    def add_path(rel):
        """rel and every link on the way to the file it names"""
        p = rel
        for _ in range(40):
            keep.add(p)
            fp = at(p)
            if not os.path.islink(fp):
                return
            t = os.readlink(fp)
            p = os.path.normpath(t.lstrip('/') if t.startswith('/') else os.path.join(os.path.dirname(p), t))

    def glob(pat):
        out = []
        if '**' in pat:
            base = pat.split('**')[0].rstrip('/')
            for dp, dn, fn in os.walk(os.path.join(full, base)):
                for n in fn + [x for x in dn if os.path.islink(os.path.join(dp, x))]:
                    out.append(os.path.relpath(os.path.join(dp, n), full))
            return out
        d = os.path.dirname(pat)
        try:
            names = os.listdir(os.path.join(full, d))
        except OSError:
            return []
        return [os.path.join(d, n) for n in names if fnmatch.fnmatch(n, os.path.basename(pat))]

    dropped = lambda rel: any(fnmatch.fnmatch(rel, p) for p in DROP)
    work, missing, seen = [], [], set()
    for r in ROOTS + MODULES:
        hits = glob(r) if '*' in r else ([r] if os.path.lexists(at(r)) else [])
        if not hits and r in ROOTS[:4]:
            missing.append(('(root)', r))
        work += hits
    while work:
        rel = work.pop()
        if rel in seen or dropped(rel):
            continue
        seen.add(rel)
        add_path(rel)
        info = elf_info(at(real(rel)))
        if not info:
            continue
        needed, runpath = info
        for n in needed:
            for d in [p.replace('$ORIGIN', os.path.dirname(real(rel))).lstrip('/') for p in runpath] + \
                     ['usr/lib', 'lib', 'usr/lib/xorg/modules']:
                c = os.path.normpath(os.path.join(d, n))
                if os.path.lexists(at(c)):
                    if dropped(real(c)):
                        missing.append((rel, n + ' (dropped)'))
                    work.append(c)
                    break
            else:
                missing.append((rel, n))
    for pat in DATA:
        for rel in glob(pat):
            if not dropped(rel):
                add_path(rel)
    if missing:
        for who, n in sorted(set(missing)):
            print('unresolved: %s needs %s' % (who, n), file=sys.stderr)
        sys.exit(1)

    if os.path.exists(slim):
        shutil.rmtree(slim)
    total = 0
    for rel in sorted(keep):
        src, dst = at(rel), os.path.join(slim, rel)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        if os.path.islink(src):
            os.symlink(os.readlink(src), dst)
        elif os.path.isfile(src):
            shutil.copy2(src, dst)
            total += os.path.getsize(src)
    for m in MOUNTS:
        os.makedirs(os.path.join(slim, m), exist_ok=True)
    for f in PLACEHOLDERS:
        if not os.path.lexists(os.path.join(slim, f)):
            open(os.path.join(slim, f), 'w').close()
    print('slim: %d files, %.1f MB' % (len(keep), total / 1e6))


if __name__ == '__main__':
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    main(sys.argv[1], sys.argv[2], [os.path.abspath(o) for o in sys.argv[3:]])
