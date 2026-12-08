#!/usr/bin/env python3
"""k94ftl.py -- the K94's raw NAND through Apple's VSVFL and YAFTL, read only.

Runs on the computer; pages come from the tablet through `k94raw batch` over
ssh (k94raw only reads), and are de-whitened here (k94white.py).  The layout
below is the K94's (K94.md has where each piece comes from):

  8 chips, 2 buses x CE0-3; Apple's chip index i = bus i % 2, CE i // 2
  (AppleIOPFMI::_fmiInitVirtToPhysMap).  2 dies a chip, 4152 blocks a die,
  128 pages a block; row = page | block-in-die << 7 | die << 20.

  VSVFL (vendor type 0x100014, 2 banks a chip): 16 banks; a virtual page vpn
  is bank vpn % 16, page (vpn // 16) % 128 of virtual block vpn // 2048; bank
  b is chip b % 8, and on that chip physical block 2 * vblock + b // 8 (the
  translation at 0x80ef7f88 in the 12H321 kernelcache).  Bad-block remapping
  is not applied yet: the first VFL context of every chip lists none.

    k94ftl.py KERNELCACHE vpn VPN [COUNT]      de-whitened pages, summarised
    k94ftl.py KERNELCACHE cxt VBLOCK           the YAFTL context starting there
"""
import os
import struct
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import k94white  # noqa: E402

HOST = os.environ.get('K94_HOST', 'root@10.55.0.2')
SSH = ['ssh', '-o', 'StrictHostKeyChecking=no', '-o', 'UserKnownHostsFile=/tmp/k94-test-hosts',
       '-o', 'ConnectTimeout=10', HOST]
K94RAW = os.environ.get('K94RAW', '/tmp/k94raw')

CHIPS, BANKS_PER_CHIP, BANKS = 8, 2, 16
PAGES, BLOCKS_PER_DIE = 128, 4152
PAGES_PER_VBLOCK = PAGES * BANKS
REC = 4 + 8192 + 12


def vpn_to_phys(vpn):
    bank, vpage = vpn % BANKS, vpn // BANKS
    vblock, page = vpage // PAGES, vpage % PAGES
    chip = bank % CHIPS
    block = 2 * vblock + bank // CHIPS
    die, blk = divmod(block, BLOCKS_PER_DIE)
    return chip % 2, chip // 2, page | blk << 7 | die << 20


class Page:
    def __init__(self, rec, row, key, table):
        self.cls, self.bits, self.uecc = chr(rec[0]), rec[1], rec[2]
        self.row = row
        raw, meta = rec[4:4 + 8192], rec[4 + 8192:4 + 8192 + 12]
        if self.cls == 'D':
            self.data = k94white.dewhiten_data(key, row, raw)
            self.meta = k94white.dewhiten_meta(table, row, meta)
        else:
            self.data, self.meta = raw, meta
        self.lpn, self.usn, self.flags = struct.unpack_from('<IIH', self.meta)


class Flash:
    def __init__(self, kernelcache):
        self.key, self.table = k94white.load(kernelcache)

    def read_rows(self, rows):
        """rows: [(bus, ce, row)] -> [Page], one ssh session"""
        if not rows:
            return []
        inp = ''.join('%d %d %x\n' % r for r in rows).encode()
        out = subprocess.run(SSH + [K94RAW + ' batch'], input=inp, stdout=subprocess.PIPE,
                             check=True).stdout
        if len(out) != REC * len(rows):
            sys.exit('k94raw batch: %d bytes for %d pages' % (len(out), len(rows)))
        return [Page(out[i * REC:(i + 1) * REC], r[2], self.key, self.table)
                for i, r in enumerate(rows)]

    def read_vpns(self, vpns):
        return self.read_rows([vpn_to_phys(v) for v in vpns])


class YAFTL:
    """The logical-to-virtual map from the newest YAFTL context ("CX01").

    A context is consecutive virtual pages in one virtual block: a header
    (magic CX01; +0x08 total pages; +0x5c virtual blocks; +0x60 pages a
    virtual block), and among the pages after it the TOC: one 32-bit virtual
    page number per index page, 0xffffffff for none.  An index page holds 2048
    32-bit virtual page numbers, one per logical page.  Context and TOC
    position are as found on the K94 (pages 4 and 5 of the copy); pages
    written after the context are not replayed yet."""

    TOC_OFFSET, TOC_PAGES = 4, 2

    def __init__(self, flash, cxt_vblock):
        self.flash = flash
        first = cxt_vblock * PAGES_PER_VBLOCK
        pages, vpn = [], first
        while vpn < first + PAGES_PER_VBLOCK:
            batch = flash.read_vpns(range(vpn, vpn + 64))
            pages += batch
            vpn += 64
            if any(p.cls == 'E' for p in batch):
                break
        heads = [i for i, p in enumerate(pages) if p.cls == 'D' and p.data[:4] == b'CX01']
        if not heads:
            sys.exit('no YAFTL context in virtual block %d' % cxt_vblock)
        h = max(heads, key=lambda i: pages[i].usn)
        self.header_vpn, self.usn = first + h, pages[h].usn
        hd = pages[h].data
        self.total_pages = struct.unpack_from('<I', hd, 8)[0]
        toc = b''.join(pages[h + self.TOC_OFFSET + i].data for i in range(self.TOC_PAGES))
        self.toc = struct.unpack('<%dI' % (len(toc) // 4), toc)
        self.index_cache = {}

    def lpn_to_vpn(self, lpns):
        """[lpn] -> [vpn or None]"""
        need = sorted({lpn // 2048 for lpn in lpns} - set(self.index_cache))
        need = [i for i in need if self.toc[i] != 0xffffffff]
        for i, p in zip(need, self.flash.read_vpns([self.toc[i] for i in need])):
            if p.cls != 'D':
                sys.exit('index page %d (vpn %d): %s' % (i, self.toc[i], p.cls))
            self.index_cache[i] = struct.unpack('<2048I', p.data)
        out = []
        for lpn in lpns:
            idx = self.index_cache.get(lpn // 2048)
            v = idx[lpn % 2048] if idx else 0xffffffff
            out.append(None if v == 0xffffffff else v)
        return out

    def read_lpns(self, lpns):
        """[lpn] -> [8192 bytes] (zeros for unmapped logical pages)"""
        vpns = self.lpn_to_vpn(lpns)
        mapped = [v for v in vpns if v is not None]
        got = dict(zip(mapped, self.flash.read_vpns(mapped)))
        out = []
        for lpn, v in zip(lpns, vpns):
            if v is None:
                out.append(bytes(8192))
                continue
            p = got[v]
            if p.cls != 'D' or p.lpn != lpn:
                sys.exit('lpn %d -> vpn %d: page %s, its metadata says lpn %d' % (lpn, v, p.cls, p.lpn))
            out.append(p.data)
        return out


def summary(vpn, p):
    asc = ''.join(chr(b) if 32 <= b < 127 else '.' for b in p.data[:16])
    return '%8d %s row %06x %s%d lpn %08x usn %08x flags %04x  %s %s' % (
        vpn, '%d/%d' % vpn_to_phys(vpn)[:2], p.row, p.cls, p.bits, p.lpn, p.usn, p.flags,
        p.data[:16].hex(), asc)


def main():
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    fl = Flash(sys.argv[1])
    cmd, arg = sys.argv[2], int(sys.argv[3], 0)
    if cmd == 'vpn':
        n = int(sys.argv[4], 0) if len(sys.argv) > 4 else 1
        vpns = list(range(arg, arg + n))
        for v, p in zip(vpns, fl.read_vpns(vpns)):
            print(summary(v, p))
    elif cmd == 'cxt':
        vpns = list(range(arg * PAGES_PER_VBLOCK, arg * PAGES_PER_VBLOCK + 48))
        for v, p in zip(vpns, fl.read_vpns(vpns)):
            print(summary(v, p))
    elif cmd == 'lpn':
        # k94ftl.py KC lpn CXT_VBLOCK LPN [COUNT] [OUT]
        ftl = YAFTL(fl, arg)
        print('context usn %08x at vpn %d: %d logical pages' % (ftl.usn, ftl.header_vpn, ftl.total_pages))
        first = int(sys.argv[4], 0)
        n = int(sys.argv[5], 0) if len(sys.argv) > 5 else 1
        lpns = list(range(first, first + n))
        datas = ftl.read_lpns(lpns)
        for lpn, v, d in zip(lpns, ftl.lpn_to_vpn(lpns), datas):
            asc = ''.join(chr(b) if 32 <= b < 127 else '.' for b in d[:32])
            print('lpn %d -> vpn %s: %s %s' % (lpn, v, d[:32].hex(), asc))
        if len(sys.argv) > 6:
            open(sys.argv[6], 'wb').write(b''.join(datas))
    else:
        sys.exit(__doc__)


if __name__ == '__main__':
    main()
