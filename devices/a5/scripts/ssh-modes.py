#!/usr/bin/env python3
"""Check the modes of ssh's paths in a newc cpio archive.

    ssh-modes.py <archive.cpio> [...]

dropbear lets root in with a key only if /root, /root/.ssh and
authorized_keys are writable by nobody but root; the host key should be
readable by nobody else.  A build machine whose umask is 002 (Ubuntu's for
a user with a private group) made /root and /etc/dropbear 0775 in the image.
./cascadia a5 build runs this on the initramfs and assemble.py on the layer.
Prints each problem, exits 1 if there is one.  Only headers are read.
"""
import stat
import sys

NO_GROUP_OTHER_WRITE = ("root", "root/.ssh", "root/.ssh/authorized_keys", "etc/dropbear")
PRIVATE_PREFIX = "etc/dropbear/"


def entries(data):
    off = 0
    while off + 110 <= len(data) and data[off:off + 6] in (b"070701", b"070702"):
        field = [int(data[off + 6 + i * 8:off + 14 + i * 8], 16) for i in range(13)]
        mode, fsize, nsize = field[1], field[6], field[11]
        name = data[off + 110:off + 110 + nsize - 1].decode("utf-8", "replace")
        off = (off + 110 + nsize + 3) & ~3
        off = (off + fsize + 3) & ~3
        if name == "TRAILER!!!":
            return
        yield name.lstrip("./") if name not in (".", "./") else ".", mode


def problems(data):
    out = []
    for name, mode in entries(data):
        perm = stat.S_IMODE(mode)
        if name in NO_GROUP_OTHER_WRITE and perm & 0o022:
            out.append("%s is %04o: writable by group or others" % (name, perm))
        elif name.startswith(PRIVATE_PREFIX) and stat.S_ISREG(mode) and perm & 0o077:
            out.append("%s is %04o: readable or writable by others than root" % (name, perm))
    return out


def main():
    bad = 0
    for path in sys.argv[1:]:
        for p in problems(open(path, "rb").read()):
            print("%s: %s" % (path, p))
            bad = 1
    return bad


if __name__ == "__main__":
    raise SystemExit(main())
