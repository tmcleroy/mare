# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""An ST-V game run from Python, for finding where it keeps things (needs numpy: /usr/bin/python3 on a Mac has it).

    cmake --build build --target mare-stv-probe
    from probe_stv import *
    p = Probe('cotton2'); p.run(1460); p.run(5, c=COIN1); p.shot('a.png'); s = p.save(); ...

The board is big-endian, and so is what `ram` holds.
"""
import ctypes as C, os
import numpy as np
from probe import write_png, sheet

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
PORTS = ['a', 'b', 'c', 'e', 'f', 'g']
B1, B2, B3, B4, DOWN, UP, RIGHT, LEFT = 1, 2, 4, 8, 16, 32, 64, 128   # (ports a and b: the players)
COIN1, COIN2, TEST, SERVICE, START1, START2 = 1, 2, 4, 8, 16, 32      # (port c)


class Probe:
    def __init__(self, game, roms=ROOT + '/../stv-roms', lib=ROOT + '/build/libmare-stv-probe.dylib'):
        self.lib = l = C.CDLL(lib)
        l.probe_open.restype = l.probe_ram.restype = l.probe_picture.restype = l.probe_hits.restype = C.c_void_p
        l.probe_save.restype = C.c_size_t
        l.probe_frame.restype = C.c_uint64
        l.probe_half.restype = l.probe_register.restype = C.c_uint32
        self.p = C.c_void_p(l.probe_open(('%s/games/%s/game.cfg' % (ROOT, game)).encode(), roms.encode()))
        assert self.p.value, 'the game did not load'

    def _ram(self, low):  # (live: a view of the board's own)
        return np.ctypeslib.as_array(C.cast(self.lib.probe_ram(self.p, low), C.POINTER(C.c_uint8)), (0x100000,))

    @property
    def ram(self): return self._ram(0)     # 0x06000000

    @property
    def low(self): return self._ram(1)     # 0x00200000

    @property
    def frame(self): return self.lib.probe_frame(self.p)

    def copy(self): return self.ram.copy()

    def run(self, frames=1, **held):
        self.lib.probe_hold(self.p, bytes(held.get(k, 0) for k in PORTS))
        self.lib.probe_run(self.p, frames)

    # How many clocks each instruction took over some frames (they are run): [(address, clocks)], the most first
    def profile(self, frames=1, second=0, most=60):
        out = np.zeros((most, 2), np.uint32)
        self.lib.probe_profile.restype = C.c_size_t
        n = self.lib.probe_profile(self.p, frames, second, out.ctypes.data_as(C.c_void_p), C.c_size_t(most))
        return [(int(a), int(c)) for a, c in out[:n]]

    def tap(self, frames=5, after=20, **held):
        self.run(frames, **held)
        self.run(after)

    def _at(self, a):
        return (self.low if (a & 0x07FFFFFF) >> 20 == 2 else self.ram)[a & 0xFFFFF:]

    def u8(self, a): return int(self._at(a)[0])
    def u16(self, a): return int.from_bytes(self._at(a)[:2].tobytes(), 'big')
    def u32(self, a): return int.from_bytes(self._at(a)[:4].tobytes(), 'big')
    def s16(self, a): return (self.u16(a) ^ 0x8000) - 0x8000
    def s32(self, a): return (self.u32(a) ^ 0x80000000) - 0x80000000

    def put(self, a, v, size):
        self._at(a)[:size] = np.frombuffer((v & (1 << 8 * size) - 1).to_bytes(size, 'big'), np.uint8)

    def save(self):
        n = self.lib.probe_save(self.p, None, C.c_size_t(0))
        b = C.create_string_buffer(n)
        self.lib.probe_save(self.p, b, C.c_size_t(n))
        return b.raw

    def load(self, state):
        assert self.lib.probe_load(self.p, state, C.c_size_t(len(state)))

    def picture(self):
        w, h = C.c_int(), C.c_int()
        d = self.lib.probe_picture(self.p, C.byref(w), C.byref(h))
        return np.ctypeslib.as_array(C.cast(d, C.POINTER(C.c_uint8)), (h.value, w.value, 4)).copy()

    def shot(self, path, zoom=1):
        write_png(path, self.picture().repeat(zoom, 0).repeat(zoom, 1))

    # What touches first..last of work RAM (and, with `code`, what runs there) while `frames` run; not what a DMA writes
    def watch(self, first=1, last=None, frames=1, reads=False, code=None, most=100000, **held):
        last = (first if first != 1 else 0) if last is None else last
        self.lib.probe_watch(self.p, C.c_uint32(first), C.c_uint32(last), int(reads), C.c_uint32(code[0] if code else 1), C.c_uint32(code[1] if code else 0), C.c_size_t(most))
        self.run(frames, **held)
        n = C.c_size_t()
        d = self.lib.probe_hits(C.byref(n))
        out = np.ctypeslib.as_array(C.cast(d, C.POINTER(C.c_uint32)), (n.value, 9)).copy() if n.value else np.zeros((0, 9), np.uint32)
        self.lib.probe_watch(self.p, C.c_uint32(1), C.c_uint32(0), 0, C.c_uint32(1), C.c_uint32(0), C.c_size_t(0))
        return [dict(kind=chr(k), pc=pc, at=a, value=v, pr=pr, size=sz, frame=f, cpu=c, r4=r4) for k, pc, a, v, pr, sz, f, c, r4 in out.tolist()]

    # The same, by the instruction: how often, and the last value
    def who(self, first, last=None, frames=60, reads=True, **held):
        seen = {}
        for h in self.watch(first, last, frames, reads, **held):
            k = (h['kind'], h['pc'], h['cpu'])
            seen[k] = (seen.get(k, (0,))[0] + 1, h['at'], h['value'], h['pr'])
        for (kind, pc, cpu), (n, at, v, pr) in sorted(seen.items()):
            print('%s %08x cpu%d x%-5d at %08x value %x pr %08x   %s' % (kind, pc, cpu, n, at, v, pr, disassemble(self, pc)))

    def half(self, a): return self.lib.probe_half(self.p, C.c_uint32(a))
    def word(self, a): return self.half(a) << 16 | self.half(a + 2)

    def code(self, a, count=40):
        print('\n'.join('%08x: %04x  %s' % (a + i * 2, self.half(a + i * 2), disassemble(self, a + i * 2)) for i in range(count)))

    # Every place in work RAM whose long word is this one: a routine's or a variable's address in the pools of what uses it
    def refs(self, value):
        r = np.frombuffer(self.ram.tobytes(), '>u4')
        return [0x06000000 + int(i) * 4 for i in np.nonzero(r == value)[0]]


def disassemble(p, at):
    w = p.half(at)
    n, m, d, low = w >> 8 & 15, w >> 4 & 15, w & 15, w & 255
    s8 = low - 256 if low & 128 else low
    s12 = (w & 0xFFF) - (0x1000 if w & 0x800 else 0)
    z = 'bwl'
    top = w >> 12
    if top == 0:
        if d in (4, 5, 6): return 'mov.%s r%d, @(r0,r%d)' % (z[d - 4], m, n)
        if d in (12, 13, 14): return 'mov.%s @(r0,r%d), r%d' % (z[d - 12], m, n)
        if d == 7: return 'mul.l r%d, r%d' % (m, n)
        if d == 15: return 'mac.l @r%d+, @r%d+' % (m, n)
        two = {0x02: 'stc sr, r%d', 0x12: 'stc gbr, r%d', 0x22: 'stc vbr, r%d', 0x03: 'bsrf r%d', 0x23: 'braf r%d', 0x0A: 'sts mach, r%d', 0x1A: 'sts macl, r%d', 0x2A: 'sts pr, r%d', 0x29: 'movt r%d'}
        if low in two: return two[low] % n
        return {0x08: 'clrt', 0x18: 'sett', 0x28: 'clrmac', 0x09: 'nop', 0x19: 'div0u', 0x0B: 'rts', 0x1B: 'sleep', 0x2B: 'rte'}.get(w, '?')
    if top == 1: return 'mov.l r%d, @(%#x,r%d)' % (m, d * 4, n)
    if top == 2:
        if d <= 2: return 'mov.%s r%d, @r%d' % (z[d], m, n)
        if 4 <= d <= 6: return 'mov.%s r%d, @-r%d' % (z[d - 4], m, n)
        return '%s r%d, r%d' % ({7: 'div0s', 8: 'tst', 9: 'and', 10: 'xor', 11: 'or', 12: 'cmp/str', 13: 'xtrct', 14: 'mulu.w', 15: 'muls.w'}.get(d, '?'), m, n)
    if top == 3:
        return '%s r%d, r%d' % ({0: 'cmp/eq', 2: 'cmp/hs', 3: 'cmp/ge', 4: 'div1', 5: 'dmulu.l', 6: 'cmp/hi', 7: 'cmp/gt', 8: 'sub', 10: 'subc', 11: 'subv', 12: 'add', 13: 'dmuls.l', 14: 'addc', 15: 'addv'}.get(d, '?'), m, n)
    if top == 4:
        if d == 15: return 'mac.w @r%d+, @r%d+' % (m, n)
        t = {0x00: 'shll', 0x01: 'shlr', 0x04: 'rotl', 0x05: 'rotr', 0x08: 'shll2', 0x09: 'shlr2', 0x10: 'dt', 0x11: 'cmp/pz', 0x15: 'cmp/pl', 0x18: 'shll8', 0x19: 'shlr8', 0x20: 'shal', 0x21: 'shar', 0x24: 'rotcl', 0x25: 'rotcr',
             0x28: 'shll16', 0x29: 'shlr16', 0x0B: 'jsr @', 0x2B: 'jmp @', 0x1B: 'tas.b @', 0x22: 'sts.l pr, @-', 0x26: 'lds.l pr, @+', 0x12: 'sts.l macl, @-', 0x16: 'lds.l macl, @+', 0x02: 'sts.l mach, @-', 0x06: 'lds.l mach, @+',
             0x0E: 'ldc sr,', 0x1E: 'ldc gbr,', 0x2E: 'ldc vbr,', 0x0A: 'lds mach,', 0x1A: 'lds macl,', 0x2A: 'lds pr,', 0x03: 'stc.l sr, @-', 0x07: 'ldc.l sr, @+', 0x13: 'stc.l gbr, @-', 0x17: 'ldc.l gbr, @+'}.get(low, '?')
        return '%s%sr%d' % (t, '' if t[-1] in '@-+' else ' ', n)
    if top == 5: return 'mov.l @(%#x,r%d), r%d' % (d * 4, m, n)
    if top == 6:
        if d <= 2: return 'mov.%s @r%d, r%d' % (z[d], m, n)
        if 4 <= d <= 6: return 'mov.%s @r%d+, r%d' % (z[d - 4], m, n)
        return '%s r%d, r%d' % ({3: 'mov', 7: 'not', 8: 'swap.b', 9: 'swap.w', 10: 'negc', 11: 'neg', 12: 'extu.b', 13: 'extu.w', 14: 'exts.b', 15: 'exts.w'}[d], m, n)
    if top == 7: return 'add #%d, r%d' % (s8, n)
    if top == 8:
        if n in (0, 1): return 'mov.%s r0, @(%#x,r%d)' % (z[n], d << n, m)
        if n in (4, 5): return 'mov.%s @(%#x,r%d), r0' % (z[n - 4], d << (n - 4), m)
        if n == 8: return 'cmp/eq #%d, r0' % s8
        return '%s %08x' % ({9: 'bt', 11: 'bf', 13: 'bt/s', 15: 'bf/s'}.get(n, '?'), at + 4 + s8 * 2)
    if top == 9:
        v = p.half(at + 4 + low * 2)
        return 'mov.w #%#x, r%d   ; %d' % (v, n, (v ^ 0x8000) - 0x8000)
    if top in (10, 11): return '%s %08x' % ('bra' if top == 10 else 'bsr', at + 4 + s12 * 2)
    if top == 12:
        if n <= 2: return 'mov.%s r0, @(%#x,gbr)' % (z[n], low << n)
        if n == 3: return 'trapa #%d' % low
        if n <= 6: return 'mov.%s @(%#x,gbr), r0' % (z[n - 4], low << (n - 4))
        if n == 7: return 'mova %08x, r0' % ((at + 4 & ~3) + low * 4)
        return '%s #%#x, %s' % (['tst', 'and', 'xor', 'or'][n & 3], low, 'r0' if n < 12 else '@(r0,gbr)')
    if top == 13:
        a = (at + 4 & ~3) + low * 4
        return 'mov.l #%08x, r%d' % (p.word(a), n)
    if top == 14: return 'mov #%d, r%d' % (s8, n)
    return '?'
