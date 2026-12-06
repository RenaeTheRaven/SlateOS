#!/usr/bin/env python3
"""machlink.py -- link ONE armv7 Mach-O object into an iOS executable.

    machlink.py OBJECT -o OUTPUT [--lib INSTALL_NAME ...] [--min 7.0] [--sdk 9.3]

Why this exists: Slate OS is built on Linux, and no Mach-O linker there does
armv7 (LLVM's ld64.lld refuses the architecture; Apple's ld64 would have to
be fetched and built).  The launcher is one small program, so it is compiled
as one object (clang -target armv7-apple-ios -marm) and this script does the
rest.  It is not a general linker.  It refuses, loudly, whatever it does not
know: Thumb code, more than one object, common symbols, lazy pointers.

What it writes:
  __PAGEZERO, __TEXT (header, the object's __TEXT sections, call stubs),
  __DATA (the object's __DATA sections, the stubs' pointers, zero-fill),
  __LINKEDIT (rebase and bind information, an empty symbol table).
  Position independent (MH_PIE); entry through LC_MAIN at _main.
  Every undefined symbol is bound by "flat lookup": dyld searches the
  libraries named with --lib, so no table of who exports what is needed and
  no Apple SDK or stub file is read.
The output is unsigned: `ldid -S` on the iPad signs it.
"""
import struct, sys, hashlib

PAGE = 0x1000
BASE = 0x4000
VANILLA, PAIR, SECTDIFF, LOCAL_SECTDIFF, PB_LA_PTR, BR24, T_BR22, T_BR32, HALF, HALF_SECTDIFF = range(10)
S_ZEROFILL, S_NON_LAZY, S_LAZY, S_STUBS = 1, 6, 7, 8


def die(msg):
    sys.exit('machlink: ' + msg)


def align(v, a):
    return (v + a - 1) & ~(a - 1)


def uleb(v):
    o = b''
    while True:
        b = v & 0x7f
        v >>= 7
        o += bytes([b | (0x80 if v else 0)])
        if not v:
            return o


def sleb(v):
    o = b''
    while True:
        b = v & 0x7f
        v >>= 7
        done = (v == 0 and not b & 0x40) or (v == -1 and b & 0x40)
        o += bytes([b | (0 if done else 0x80)])
        if done:
            return o


class Sect:
    pass


def parse(data):
    magic, cpu, sub, ftype, ncmds, sizeofcmds, flags = struct.unpack_from('<7I', data, 0)
    if magic != 0xfeedface or cpu != 12 or ftype != 1:
        die('not a 32-bit ARM Mach-O object')
    sects, syms, indirect = [], [], []
    off = 28
    for _ in range(ncmds):
        cmd, size = struct.unpack_from('<2I', data, off)
        if cmd == 1:                                    # LC_SEGMENT
            nsects = struct.unpack_from('<I', data, off + 48)[0]
            for i in range(nsects):
                o = off + 56 + 68 * i
                s = Sect()
                s.name = data[o:o + 16].rstrip(b'\0').decode()
                s.seg = data[o + 16:o + 32].rstrip(b'\0').decode()
                s.addr, s.size, s.off, s.align, s.reloff, s.nreloc, s.flags, s.r1, s.r2 = struct.unpack_from('<9I', data, o + 32)
                s.type = s.flags & 0xff
                s.data = bytearray(b'' if s.type == S_ZEROFILL else data[s.off:s.off + s.size])
                s.relocs = [struct.unpack_from('<2I', data, s.reloff + 8 * k) for k in range(s.nreloc)]
                s.final = None
                sects.append(s)
        elif cmd == 2:                                  # LC_SYMTAB
            symoff, nsyms, stroff, strsize = struct.unpack_from('<4I', data, off + 8)
            for i in range(nsyms):
                strx, ntype, nsect, desc, value = struct.unpack_from('<IBBHI', data, symoff + 12 * i)
                end = data.index(b'\0', stroff + strx)
                syms.append((data[stroff + strx:end].decode(), ntype, nsect, desc, value))
        elif cmd == 0xb:                                # LC_DYSYMTAB
            f = struct.unpack_from('<18I', data, off + 8)
            indirect = [struct.unpack_from('<I', data, f[12] + 4 * i)[0] for i in range(f[13])]
        off += size
    return sects, syms, indirect


def link(objpath, outpath, libs, minver, sdkver):
    sects, syms, indirect = parse(open(objpath, 'rb').read())
    for name, ntype, nsect, desc, value in syms:
        if ntype & 0x0e == 0xe and desc & 0x0008:
            die('%s is Thumb code: compile with -marm' % name)
        if ntype & 0x0e == 0 and value:
            die('%s is a common symbol: compile with -fno-common' % name)
    keep = [s for s in sects if s.seg in ('__TEXT', '__DATA')]
    for s in keep:
        if s.type in (S_LAZY, S_STUBS):
            die('section %s,%s has a type this linker does not do' % (s.seg, s.name))
    text = [s for s in keep if s.seg == '__TEXT']
    dat = [s for s in keep if s.seg == '__DATA' and s.type != S_ZEROFILL]
    zero = [s for s in keep if s.seg == '__DATA' and s.type == S_ZEROFILL]

    # undefined symbols that are called need a stub; count them first
    def undefined(i):
        return syms[i][1] & 0x0e == 0
    called = []
    for s in keep:
        k = 0
        while k < len(s.relocs):
            w0, w1 = s.relocs[k]
            if not w0 & 0x80000000:
                typ = w1 >> 28
                if typ == BR24 and (w1 >> 27) & 1 and undefined(w1 & 0xffffff) and (w1 & 0xffffff) not in called:
                    called.append(w1 & 0xffffff)
                if typ in (T_BR22, T_BR32):
                    die('Thumb branch in %s: compile with -marm' % s.name)
            k += 1
    stubs = Sect(); stubs.name, stubs.seg, stubs.align, stubs.flags, stubs.type = '__slate_stubs', '__TEXT', 2, 0x80000400, 0
    stubs.data = bytearray(16 * len(called)); stubs.size = len(stubs.data); stubs.relocs = []; stubs.addr = None
    got = Sect(); got.name, got.seg, got.align, got.flags, got.type = '__slate_got', '__DATA', 2, 0, 0
    got.data = bytearray(4 * len(called)); got.size = len(got.data); got.relocs = []; got.addr = None

    # ---- layout
    text_out = text + [stubs]
    data_out = dat + [got]
    addr = BASE + PAGE                                   # one page for the header and load commands
    for s in text_out:
        addr = align(addr, 1 << s.align); s.final = addr; addr += s.size
    text_end = align(addr, PAGE)
    addr = text_end
    for s in data_out:
        addr = align(addr, 1 << s.align); s.final = addr; addr += s.size
    data_file_end = align(addr, PAGE)
    for s in zero:
        addr = align(addr, 1 << s.align); s.final = addr; addr += s.size
    data_end = align(addr, PAGE)
    data_base = text_end

    def by_number(n):
        return sects[n - 1]

    def containing(a, prefer=None):
        if prefer is not None and prefer.addr <= a <= prefer.addr + prefer.size + 16:
            return prefer
        best = None
        for s in sects:
            if s.addr <= a < s.addr + s.size:
                return s
            if s.addr + s.size == a:
                best = s                                  # a label at the very end of a section
        if best is None:
            die('address %#x of the object is in no section' % a)
        return best

    def move(a, s):
        if s.final is None:
            die('a reference into %s,%s, which is not linked' % (s.seg, s.name))
        return s.final + (a - s.addr)

    def symaddr(i):
        name, ntype, nsect, desc, value = syms[i]
        if ntype & 0x0e != 0xe:
            die('symbol %s: neither defined in a section nor undefined' % name)
        return move(value, by_number(nsect))

    rebases, binds = [], []                              # (address) ; (address, name, addend)

    def data_only(s, where, what):
        if s.seg != '__DATA':
            die('%s at %s+%#x: only data sections can hold addresses that dyld fills in' % (what, s.name, where))

    stub_of = {}
    for n, i in enumerate(called):
        a = stubs.final + 16 * n
        g = got.final + 4 * n
        struct.pack_into('<4I', stubs.data, 16 * n, 0xe59fc004, 0xe08fc00c, 0xe59cf000, (g - (a + 12)) & 0xffffffff)
        binds.append((g, syms[i][0], 0))
        stub_of[i] = a

    def movimm(insn):
        return ((insn >> 4) & 0xf000) | (insn & 0xfff)

    def setimm(insn, v):
        return (insn & 0xfff0f000) | ((v << 4) & 0xf0000) | (v & 0xfff)

    for s in keep:
        if s.type == S_NON_LAZY:                         # the compiler's own pointers to outside symbols
            for n in range(s.size // 4):
                i = indirect[s.r1 + n]
                at = s.final + 4 * n
                if i & 0x80000000:                       # INDIRECT_SYMBOL_LOCAL
                    v = struct.unpack_from('<I', s.data, 4 * n)[0]
                    struct.pack_into('<I', s.data, 4 * n, move(v, containing(v)))
                    rebases.append(at)
                elif undefined(i):
                    struct.pack_into('<I', s.data, 4 * n, 0)
                    binds.append((at, syms[i][0], 0))
                else:
                    struct.pack_into('<I', s.data, 4 * n, symaddr(i))
                    rebases.append(at)
        k = 0
        while k < len(s.relocs):
            w0, w1 = s.relocs[k]
            scattered = bool(w0 & 0x80000000)
            if scattered:
                where, typ, length, pcrel, value = w0 & 0xffffff, (w0 >> 24) & 0xf, (w0 >> 28) & 3, (w0 >> 30) & 1, w1
                extern, num = 0, 0
            else:
                where, num, pcrel, length, extern, typ = w0, w1 & 0xffffff, (w1 >> 24) & 1, (w1 >> 25) & 3, (w1 >> 27) & 1, w1 >> 28
            pair = None
            if typ in (SECTDIFF, LOCAL_SECTDIFF, HALF, HALF_SECTDIFF):
                p0, p1 = s.relocs[k + 1]
                ptype = (p0 >> 24) & 0xf if p0 & 0x80000000 else p1 >> 28
                if ptype != PAIR:
                    die('%s+%#x: a relocation of type %d without its pair' % (s.name, where, typ))
                pair = (p0, p1)
                k += 1
            k += 1
            P = s.final + where
            word = struct.unpack_from('<I', s.data, where)[0]
            if typ == VANILLA:
                if length != 2 or pcrel:
                    die('%s+%#x: an address that is not 32 bits wide' % (s.name, where))
                data_only(s, where, 'an address')
                if scattered:
                    new = move(value, containing(value)) + ((word - value) & 0xffffffff)
                    rebases.append(P)
                elif extern and undefined(num):
                    binds.append((P, syms[num][0], word if word < 0x80000000 else word - (1 << 32)))
                    new = 0
                elif extern:
                    new = symaddr(num) + word
                    rebases.append(P)
                else:
                    new = move(word, by_number(num))
                    rebases.append(P)
                struct.pack_into('<I', s.data, where, new & 0xffffffff)
            elif typ == BR24:
                disp = (word & 0xffffff) << 2
                if disp & 0x2000000:
                    disp -= 0x4000000
                if scattered:
                    target = move(value, containing(value)) + (s.addr + where + 8 + disp - value)
                elif extern:
                    addend = s.addr + where + 8 + disp            # the object encodes it as if the symbol were at 0
                    target = (stub_of[num] if undefined(num) else symaddr(num)) + addend
                else:
                    target = move(s.addr + where + 8 + disp, by_number(num))
                d = target - (P + 8)
                if d & 3 or not -0x2000000 <= d < 0x2000000:
                    die('%s+%#x: branch out of reach or to Thumb code' % (s.name, where))
                struct.pack_into('<I', s.data, where, (word & 0xff000000) | ((d >> 2) & 0xffffff))
            elif typ in (HALF, HALF_SECTDIFF):
                if length & 2:
                    die('%s+%#x: Thumb movw/movt: compile with -marm' % (s.name, where))
                other = pair[0] & 0xffff
                full = (movimm(word) << 16 | other) if length & 1 else (other << 16 | movimm(word))
                if typ == HALF_SECTDIFF:
                    A, B = value, pair[1]
                    new = move(A, containing(A)) - move(B, containing(B, s)) + ((full - (A - B)) & 0xffffffff)
                else:
                    die('%s+%#x: an absolute movw/movt: compile as position-independent code (no -mdynamic-no-pic)' % (s.name, where))
                new &= 0xffffffff
                struct.pack_into('<I', s.data, where, setimm(word, (new >> 16) if length & 1 else (new & 0xffff)))
            elif typ in (SECTDIFF, LOCAL_SECTDIFF):
                if length != 2:
                    die('%s+%#x: a difference that is not 32 bits wide' % (s.name, where))
                A, B = value, pair[1]
                new = move(A, containing(A)) - move(B, containing(B, s)) + ((word - (A - B)) & 0xffffffff)
                struct.pack_into('<I', s.data, where, new & 0xffffffff)
            else:
                die('%s+%#x: relocation type %d is not handled' % (s.name, where, typ))

    main = [i for i, sy in enumerate(syms) if sy[0] == '_main' and sy[1] & 0x0e == 0xe]
    if not main:
        die('no _main')
    entry = symaddr(main[0])

    # ---- __LINKEDIT
    def seg_off(a):
        if not data_base <= a < data_end:
            die('address %#x to fill in is outside __DATA' % a)
        return a - data_base
    reb = bytes([0x11])                                  # REBASE_OPCODE_SET_TYPE_IMM pointer
    for a in sorted(set(rebases)):
        reb += bytes([0x20 | 2]) + uleb(seg_off(a)) + bytes([0x51])
    reb += b'\0'
    bnd = bytes([0x51, 0x3e])                            # type pointer; BIND_SPECIAL_DYLIB_FLAT_LOOKUP
    for a, name, addend in sorted(binds):
        bnd += bytes([0x40]) + name.encode() + b'\0'
        bnd += bytes([0x60]) + sleb(addend)
        bnd += bytes([0x70 | 2]) + uleb(seg_off(a)) + bytes([0x90])
    bnd += b'\0'
    reb += b'\0' * (-len(reb) % 4)
    bnd += b'\0' * (-len(bnd) % 4)
    strtab = b' \0\0\0'
    link_file = data_file_end - BASE
    linkedit = reb + bnd + strtab
    link_vm = data_end

    # ---- load commands
    def seg(name, vmaddr, vmsize, fileoff, filesize, prot, ss):
        c = struct.pack('<2I16s8I', 1, 56 + 68 * len(ss), name.encode(), vmaddr, vmsize, fileoff, filesize, prot, prot, len(ss), 0)
        for s in ss:
            zf = s.type == S_ZEROFILL
            flags = s.flags if s.type != S_NON_LAZY else (s.flags & ~0xff)
            c += struct.pack('<16s16s9I', s.name.encode(), s.seg.encode(), s.final, s.size,
                             0 if zf else s.final - BASE, s.align, 0, 0, flags, 0, 0)
        return c

    def strcmd(cmd, fixed, s):
        body = s.encode() + b'\0'
        body += b'\0' * (-(8 + len(fixed) + len(body)) % 4)
        return struct.pack('<2I', cmd, 8 + len(fixed) + len(body)) + fixed + body

    def ver(v):
        p = [int(x) for x in v.split('.')] + [0, 0]
        return p[0] << 16 | p[1] << 8 | p[2]

    cmds = [seg('__PAGEZERO', 0, BASE, 0, 0, 0, []),
            seg('__TEXT', BASE, text_end - BASE, 0, text_end - BASE, 5, text_out),
            seg('__DATA', data_base, data_end - data_base, data_base - BASE, data_file_end - data_base, 3, data_out + zero),
            struct.pack('<2I16s8I', 1, 56, b'__LINKEDIT', link_vm, align(len(linkedit), PAGE), link_file, len(linkedit), 1, 1, 0, 0),
            struct.pack('<12I', 0x80000022, 48, link_file, len(reb), link_file + len(reb), len(bnd), 0, 0, 0, 0, 0, 0),
            struct.pack('<6I', 2, 24, link_file + len(reb) + len(bnd), 0, link_file + len(reb) + len(bnd), len(strtab)),
            struct.pack('<20I', 0xb, 80, *([0] * 18)),
            strcmd(0xe, struct.pack('<I', 12), '/usr/lib/dyld'),
            struct.pack('<2I16s', 0x1b, 24, hashlib.md5(b''.join(bytes(s.data) for s in text_out + data_out)).digest()),
            struct.pack('<4I', 0x25, 16, ver(minver), ver(sdkver)),
            struct.pack('<2I2Q', 0x80000028, 24, entry - BASE, 0)]
    for lib in libs:
        cmds.append(strcmd(0xc, struct.pack('<4I', 24, 2, 0x10000, 0x10000), lib))
    lc = b''.join(cmds)
    if 28 + len(lc) + 64 > PAGE:
        die('the load commands do not fit in the first page')
    out = bytearray(link_file + len(linkedit))
    struct.pack_into('<7I', out, 0, 0xfeedface, 12, 9, 2, len(cmds), len(lc), 0x4 | 0x80 | 0x200000)
    out[28:28 + len(lc)] = lc
    for s in text_out + data_out:
        out[s.final - BASE:s.final - BASE + s.size] = s.data
    out[link_file:] = linkedit
    open(outpath, 'wb').write(out)
    print('machlink: %s: %d bytes, %d stubs, %d bound, %d rebased, entry %#x' % (outpath, len(out), len(called), len(binds), len(set(rebases)), entry))
    for a, name, addend in sorted(binds, key=lambda b: b[1]):
        print('  needs %s' % name)


def main(argv):
    obj = out = None
    libs, minver, sdkver = [], '7.0', '9.3'
    i = 0
    while i < len(argv):
        a = argv[i]
        if a == '-o':
            out = argv[i + 1]; i += 1
        elif a == '--lib':
            libs.append(argv[i + 1]); i += 1
        elif a == '--min':
            minver = argv[i + 1]; i += 1
        elif a == '--sdk':
            sdkver = argv[i + 1]; i += 1
        elif obj is None:
            obj = a
        else:
            die('one object only')
        i += 1
    if not obj or not out:
        sys.exit(__doc__)
    link(obj, out, libs or ['/usr/lib/libSystem.B.dylib'], minver, sdkver)


if __name__ == '__main__':
    main(sys.argv[1:])
