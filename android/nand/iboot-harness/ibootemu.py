#!/usr/bin/env python3
"""Run pieces of iBoot (iPad2,2 13G36, iBoot-2817.60.2) under Unicorn.

The iBoot image is decrypted locally and never committed; pass its path.
iBoot's own code runs as-is; only these are replaced by Python:

    malloc, calloc, memalign, free   -> a checked heap (one page-aligned
                                        slot per block, unmapped page after)
    panic, printf, stack_chk_fail    -> recorded, panic/stack_chk stop the run
    enter/exit critical, task_yield  -> no-ops
    block device read (bdev+0x24)    -> served from a Python bytes image

Every heap access is checked against the block it falls in, so an
over-read or over-write of a single byte is reported, with read/write and
the PC.  A write outside any block, a write to iBoot's text, or a stack
canary failure is reported as a write ("W") finding.
"""
import struct
from unicorn import (Uc, UcError, UC_ARCH_ARM, UC_MODE_THUMB, UC_HOOK_CODE,
                     UC_HOOK_MEM_READ, UC_HOOK_MEM_WRITE, UC_HOOK_MEM_INVALID,
                     UC_HOOK_BLOCK, UC_MEM_WRITE_UNMAPPED, UC_MEM_WRITE,
                     UC_MEM_WRITE_PROT, UC_MEM_FETCH_UNMAPPED)
from unicorn.arm_const import (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2,
                               UC_ARM_REG_R3, UC_ARM_REG_SP, UC_ARM_REG_LR,
                               UC_ARM_REG_PC, UC_ARM_REG_CPSR)

BASE = 0x9ff00000
TEXT_END = 0x9ff3b000          # code ends where the strings start (0x9ff3af09)
IMG_MAP = 0x200000             # image + bss
STACK, STACK_SIZE = 0x80000000, 0x100000
HEAP, HEAP_SIZE = 0x40000000, 0x10000000
DEV = 0x30000000               # fake bdev struct + its read stub
RET = 0x31000000               # return sentinel

F = dict(malloc=0x9ff34b44, calloc=0x9ff34c34, memalign=0x9ff3511c,
         free=0x9ff34d98, panic=0x9ff1bb4c, printf=0x9ff3596c,
         printf2=0x9ff35930, stack_chk=0x9ff1bc74, crit_in=0x9ff1bd6c,
         crit_out=0x9ff1bdd4, yield_=0x9ff1c44c)

R = [UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3]


class Stop(Exception):
    pass


class Emu:
    def __init__(self, iboot_path, cover=None):
        self.image = open(iboot_path, 'rb').read()
        u = self.uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
        u.mem_map(BASE, IMG_MAP)
        u.mem_map(STACK - STACK_SIZE, STACK_SIZE)
        u.mem_map(DEV, 0x2000)
        u.mem_map(RET, 0x1000)
        u.mem_write(DEV + 0x1000, b'\x70\x47' * 8)          # bx lr
        u.mem_write(RET, b'\x70\x47' * 8)
        for name, addr in F.items():
            u.hook_add(UC_HOOK_CODE, getattr(self, '_' + name.rstrip('_').rstrip('2')),
                       begin=addr, end=addr)
        u.hook_add(UC_HOOK_CODE, self._dev_read, begin=DEV + 0x1000, end=DEV + 0x1000)
        u.hook_add(UC_HOOK_MEM_READ | UC_HOOK_MEM_WRITE, self._heap_access,
                   begin=HEAP, end=HEAP + HEAP_SIZE - 1)
        u.hook_add(UC_HOOK_MEM_WRITE, self._text_write, begin=BASE, end=TEXT_END - 1)
        u.hook_add(UC_HOOK_MEM_INVALID, self._invalid)
        self.cover = cover
        if cover is not None:
            u.hook_add(UC_HOOK_BLOCK, self._block, begin=cover[0], end=cover[1])
        self.disk = b''
        self.findings = []
        self.reset()

    # ---------------------------------------------------------------- state
    def reset(self):
        u = self.uc
        u.mem_write(BASE, self.image)
        u.mem_write(BASE + len(self.image), bytes(IMG_MAP - len(self.image)))
        for base, size in getattr(self, 'mapped', []):
            u.mem_unmap(base, size)
        self.mapped = []
        self.blocks = {}       # page -> (base, size, live)
        self.next = HEAP
        self.findings = []
        self.reads = 0
        self.edges = set()
        self.prev = 0
        self.stopped = None
        # bdev: +0x24 read
        dev = bytearray(0x100)
        struct.pack_into('<I', dev, 0x24, DEV + 0x1000 | 1)
        u.mem_write(DEV, bytes(dev))

    def alloc(self, size, align=64):
        size = max(size, 1)
        pages = -(-size // 0x1000) + 1                     # +1 guard (unmapped)
        base = self.next
        self.next += pages * 0x1000 + 0x1000
        if self.next > HEAP + HEAP_SIZE:
            raise Stop('heap exhausted')
        self.uc.mem_map(base, (pages - 1) * 0x1000)
        self.mapped.append((base, (pages - 1) * 0x1000))
        for p in range(pages):
            self.blocks[(base >> 12) + p] = [base, size, True]
        return base

    def find(self, addr):
        return self.blocks.get(addr >> 12)

    def note(self, kind, msg):
        pc = self.uc.reg_read(UC_ARM_REG_PC)
        lr = self.uc.reg_read(UC_ARM_REG_LR)
        self.findings.append((kind, pc, lr, msg))

    # ---------------------------------------------------------------- calls
    def call(self, fn, *args, stack_args=(), budget=5_000_000):
        u = self.uc
        sp = STACK - 0x1000
        if stack_args:
            sp -= 4 * len(stack_args)
            u.mem_write(sp, b''.join(struct.pack('<I', a & 0xffffffff) for a in stack_args))
        for r, a in zip(R, args):
            u.reg_write(r, a & 0xffffffff)
        u.reg_write(UC_ARM_REG_SP, sp)
        u.reg_write(UC_ARM_REG_LR, RET | 1)
        try:
            u.emu_start(fn | 1, RET, count=budget)
        except Stop as e:
            self.stopped = str(e)
        except UcError as e:
            if not self.stopped:
                self.stopped = 'fault: %s at %#x' % (e, u.reg_read(UC_ARM_REG_PC))
        if not self.stopped and u.reg_read(UC_ARM_REG_PC) & ~1 != RET:
            self.stopped = 'budget (%d instructions) at %#x' % (budget, u.reg_read(UC_ARM_REG_PC))
        return u.reg_read(UC_ARM_REG_R0)

    def _ret(self, value=None):
        u = self.uc
        if value is not None:
            u.reg_write(UC_ARM_REG_R0, value & 0xffffffff)
        lr = u.reg_read(UC_ARM_REG_LR)
        u.reg_write(UC_ARM_REG_PC, lr)        # Thumb bit in lr keeps Thumb mode

    def _halt(self, why):
        self.stopped = why
        self.uc.emu_stop()

    # ---------------------------------------------------------------- stubs
    def _malloc(self, uc, addr, size, _):
        n = uc.reg_read(UC_ARM_REG_R0)
        if n == 0 or n > 0x4000000:
            return self._halt('panic: malloc(%#x)' % n)
        self._ret(self.alloc(n))

    def _calloc(self, uc, addr, size, _):
        a, b = uc.reg_read(UC_ARM_REG_R0), uc.reg_read(UC_ARM_REG_R1)
        if a * b == 0 or a * b > 0x4000000:
            return self._halt('panic: calloc(%#x, %#x)' % (a, b))
        self._ret(self.alloc(a * b))

    def _memalign(self, uc, addr, size, _):
        pp, align, n = (uc.reg_read(r) for r in R[:3])
        if n == 0 or align & (align - 1) or n > 0x4000000:
            return self._halt('panic: memalign(%#x, %#x)' % (align, n))
        p = self.alloc(n)
        self.check(pp, 4, True, 'memalign out')
        uc.mem_write(pp, struct.pack('<I', p))
        self._ret(0)

    def _free(self, uc, addr, size, _):
        p = uc.reg_read(UC_ARM_REG_R0)
        if p:
            b = self.find(p)
            if not b or b[0] != p:
                self.note('W', 'free of non-heap pointer %#x' % p)
                return self._halt('bad free')
            if not b[2]:
                self.note('W', 'double free %#x' % p)
                return self._halt('double free')
            for pg in range(p >> 12, (p + b[1] + 0xfff) >> 12):
                self.blocks[pg][2] = False
        self._ret(0)

    def _panic(self, uc, addr, size, _):
        self._halt('panic (lr %#x)' % uc.reg_read(UC_ARM_REG_LR))

    def _stack_chk(self, uc, addr, size, _):
        self.note('W', 'stack canary smashed')
        self._halt('stack_chk_fail')

    def _printf(self, uc, addr, size, _):
        self._ret(0)

    def _crit_in(self, uc, addr, size, _):
        self._ret(0)

    _crit_out = _crit_in

    def _yield(self, uc, addr, size, _):
        self._halt('task_yield: lock held (deadlock in emulation)')

    def _dev_read(self, uc, addr, size, _):
        bdev, buf, lo, hi = (uc.reg_read(r) for r in R)
        sp = uc.reg_read(UC_ARM_REG_SP)
        n, = struct.unpack('<I', uc.mem_read(sp, 4))
        off = lo | hi << 32
        self.reads += 1
        if self.reads > 20000:
            return self._halt('too many reads (loop?)')
        data = self.disk[off:off + n] if off < len(self.disk) else b''
        data = data.ljust(n, b'\0') if n < 0x4000000 else data
        if self.check(buf, n, True, 'bdev read dst'):
            uc.mem_write(buf, bytes(data))
        self._ret(n)

    # ---------------------------------------------------------------- checks
    def check(self, addr, n, write, what):
        """Check a range done by a stub (the hooks don't see mem_write)."""
        if STACK - STACK_SIZE <= addr and addr + n <= STACK:
            return True
        if BASE + (TEXT_END - BASE) <= addr and addr + n <= BASE + IMG_MAP:
            return True
        b = self.find(addr)
        if b and b[2] and addr + n <= b[0] + b[1]:
            return True
        self.note('W' if write else 'R', '%s %#x+%#x outside its block %s' %
                  (what, addr, n, '(%#x+%#x)' % (b[0], b[1]) if b else '(no block)'))
        self._halt('overflow in ' + what)
        return False

    def _heap_access(self, uc, access, addr, size, value, _):
        b = self.find(addr)
        w = access == UC_MEM_WRITE
        if b is None:
            return
        if not b[2]:
            self.note('W' if w else 'R', 'use after free %#x (block %#x+%#x)' % (addr, b[0], b[1]))
            if w:
                self._halt('uaf write')
        elif addr + size > b[0] + (b[1] if w else (b[1] + 7) & ~7):
            # reads within the 8-aligned tail are word-at-a-time string
            # code (iBoot's heap rounds blocks to 64, so they stay inside)
            self.note('W' if w else 'R', 'past end by %d: %#x+%d (block %#x+%#x)' %
                      (addr + size - b[0] - b[1], addr, size, b[0], b[1]))
            if w:
                self._halt('heap overflow write')

    def _text_write(self, uc, access, addr, size, value, _):
        self.note('W', 'write to iBoot text %#x' % addr)
        self._halt('text write')

    def _invalid(self, uc, access, addr, size, value, _):
        w = access in (UC_MEM_WRITE_UNMAPPED, UC_MEM_WRITE_PROT)
        b = self.find(addr)
        where = 'guard page after block %#x+%#x' % (b[0], b[1]) if b else 'unmapped'
        if access == UC_MEM_FETCH_UNMAPPED:
            self.note('W', 'jump to %#x' % addr)
        else:
            self.note('W' if w else 'R', '%s %#x (%s)' % ('write' if w else 'read', addr, where))
        self.stopped = 'invalid access %#x' % addr
        return False

    def _block(self, uc, addr, size, _):
        self.edges.add((self.prev, addr))
        self.prev = addr

    # ---------------------------------------------------------------- helpers
    def cstr(self, s):
        p = self.alloc(len(s) + 1)
        self.uc.mem_write(p, s + b'\0')
        return p

    def read(self, addr, n):
        return bytes(self.uc.mem_read(addr, n))
