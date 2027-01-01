# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""A ZN game run from Python, for finding where it keeps things (needs numpy: /usr/bin/python3 on a Mac has it).

    cmake --build build --target mare-zn-probe
    from probe import Probe
    p = Probe('sfex2p'); p.run(1600); p.run(5, system=0x10); p.shot('a.png'); s = p.save(); ...
"""
import ctypes as C, os, struct, zlib
import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
PORTS = ['p1', 'p2', 'service', 'system', 'p3', 'p4', 'kick1', 'kick2']
UP, DOWN, LEFT, RIGHT, B1, B2, B3, B4 = 1, 2, 4, 8, 16, 32, 64, 128  # (a player's port)
START1, START2, COIN1, COIN2 = 1, 2, 0x10, 0x20                       # (system)
REGS = 'zero at v0 v1 a0 a1 a2 a3 t0 t1 t2 t3 t4 t5 t6 t7 s0 s1 s2 s3 s4 s5 s6 s7 t8 t9 k0 k1 gp sp fp ra'.split()


def write_png(path, rgba):
    h, w = rgba.shape[:2]
    raw = b''.join(b'\0' + rgba[y, :, :3].tobytes() for y in range(h))
    part = lambda k, d: struct.pack('>I', len(d)) + k + d + struct.pack('>I', zlib.crc32(k + d))
    with open(path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' + part(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)) + part(b'IDAT', zlib.compress(raw)) + part(b'IEND', b''))


class Probe:
    def __init__(self, game, roms=ROOT + '/../zn-roms', lib=ROOT + '/build/libmare-zn-probe.dylib'):
        self.lib = l = C.CDLL(lib)
        l.probe_open.restype = l.probe_ram.restype = l.probe_scratch.restype = l.probe_eeprom.restype = l.probe_picture.restype = l.probe_hits.restype = C.c_void_p
        l.probe_save.restype = C.c_size_t
        l.probe_frame.restype = C.c_uint64
        l.probe_word.restype = C.c_uint32
        cfg = '%s/games/%s/game.cfg' % (ROOT, game)
        self.p = C.c_void_p(l.probe_open(cfg.encode(), roms.encode()))
        assert self.p.value, 'the game did not load'
        self.held = {}

    @property
    def ram(self):  # (live: a view of the board's own)
        return np.ctypeslib.as_array(C.cast(self.lib.probe_ram(self.p), C.POINTER(C.c_uint8)), (0x400000,))

    @property
    def scratch(self):  # (the CPU's own 1 KB, at 0x1F800000; live as well)
        return np.ctypeslib.as_array(C.cast(self.lib.probe_scratch(self.p), C.POINTER(C.c_uint8)), (0x400,))

    @property
    def eeprom(self):  # (the board's settings: put a run's own into a new Probe for a second start)
        n = C.c_int()
        d = self.lib.probe_eeprom(self.p, C.byref(n))
        return np.ctypeslib.as_array(C.cast(d, C.POINTER(C.c_uint8)), (n.value,))

    @property
    def frame(self):
        return self.lib.probe_frame(self.p)

    def copy(self):
        return self.ram.copy()

    def run(self, frames=1, **held):
        self.lib.probe_hold(self.p, bytes(held.get(k, self.held.get(k, 0)) for k in PORTS))
        self.lib.probe_run(self.p, frames)

    def u8(self, a): return int(self.ram[a & 0x3FFFFF])
    def u16(self, a): return int.from_bytes(self.ram[a & 0x3FFFFF:][:2].tobytes(), 'little')
    def u32(self, a): return int.from_bytes(self.ram[a & 0x3FFFFF:][:4].tobytes(), 'little')
    def s16(self, a): return (self.u16(a) ^ 0x8000) - 0x8000
    def s32(self, a): return (self.u32(a) ^ 0x80000000) - 0x80000000

    def put(self, a, v, size):
        self.ram[a & 0x3FFFFF:][:size] = np.frombuffer((v & (1 << 8 * size) - 1).to_bytes(size, 'little'), np.uint8)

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

    # What touches first..last, in RAM or the scratch memory (hits there are at 0x400000 on) (and, with `code`, what runs there) while `frames` run
    def watch(self, first, last=None, frames=1, reads=False, code=None, most=100000, **held):
        last = first if last is None else last
        self.lib.probe_watch(C.c_uint32(first), C.c_uint32(last), int(reads), C.c_uint32(code[0] if code else 1), C.c_uint32(code[1] if code else 0), C.c_size_t(most))
        self.run(frames, **held)
        n = C.c_size_t()
        d = self.lib.probe_hits(C.byref(n))
        out = np.ctypeslib.as_array(C.cast(d, C.POINTER(C.c_uint32)), (n.value, 9)).copy() if n.value else np.zeros((0, 9), np.uint32)
        self.lib.probe_watch(1, 0, 0, 1, 0, C.c_size_t(0))
        return [dict(kind=chr(k), pc=int(pc) - (0 if chr(k) == 'x' else 8) & 0x1FFFFFFF, at=int(a), value=int(v), ra=int(ra), size=int(sz), frame=int(f), a0=int(a0), clock=int(c)) for k, pc, a, v, ra, sz, f, a0, c in out.tolist()]

    def code(self, a, count=40):
        return '\n'.join('%08x: %08x  %s' % (a + i * 4, w, disassemble(w, a + i * 4)) for i in range(count) for w in [self.word(a + i * 4)])

    def word(self, a):
        return self.lib.probe_word(self.p, C.c_uint32(a))


def disassemble(w, at):
    op, rs, rt, rd, sh, fn, imm = w >> 26, w >> 21 & 31, w >> 16 & 31, w >> 11 & 31, w >> 6 & 31, w & 63, w & 0xFFFF
    s = imm - 0x10000 if imm & 0x8000 else imm
    R = REGS
    if not w:
        return 'nop'
    if op == 0:
        three = {32: 'add', 33: 'addu', 34: 'sub', 35: 'subu', 36: 'and', 37: 'or', 38: 'xor', 39: 'nor', 42: 'slt', 43: 'sltu'}
        if fn in three:
            return 'move %s, %s' % (R[rd], R[rs]) if fn in (33, 37) and rt == 0 else '%s %s, %s, %s' % (three[fn], R[rd], R[rs], R[rt])
        if fn in (0, 2, 3):
            return '%s %s, %s, %d' % ({0: 'sll', 2: 'srl', 3: 'sra'}[fn], R[rd], R[rt], sh)
        if fn in (4, 6, 7):
            return '%s %s, %s, %s' % ({4: 'sllv', 6: 'srlv', 7: 'srav'}[fn], R[rd], R[rt], R[rs])
        if fn in (24, 25, 26, 27):
            return '%s %s, %s' % ({24: 'mult', 25: 'multu', 26: 'div', 27: 'divu'}[fn], R[rs], R[rt])
        return {8: 'jr ' + R[rs], 9: 'jalr ' + R[rs], 12: 'syscall', 13: 'break', 16: 'mfhi ' + R[rd], 18: 'mflo ' + R[rd], 17: 'mthi ' + R[rs], 19: 'mtlo ' + R[rs]}.get(fn, '?%08x' % w)
    to = at + 4 + s * 4
    if op == 1:
        return '%s %s, %08x' % ({0: 'bltz', 1: 'bgez', 16: 'bltzal', 17: 'bgezal'}.get(rt, '?'), R[rs], to)
    if op in (2, 3):
        return '%s %08x' % ('j' if op == 2 else 'jal', (at & 0xF0000000) | (w & 0x3FFFFFF) << 2)
    if op in (4, 5):
        return '%s %s, %s, %08x' % ('beq' if op == 4 else 'bne', R[rs], R[rt], to)
    if op in (6, 7):
        return '%s %s, %08x' % ('blez' if op == 6 else 'bgtz', R[rs], to)
    if op in (8, 9, 10, 11):
        return 'li %s, %d' % (R[rt], s) if op == 9 and rs == 0 else '%s %s, %s, %d' % ({8: 'addi', 9: 'addiu', 10: 'slti', 11: 'sltiu'}[op], R[rt], R[rs], s)
    if op in (12, 13, 14):
        return '%s %s, %s, 0x%x' % ({12: 'andi', 13: 'ori', 14: 'xori'}[op], R[rt], R[rs], imm)
    if op == 15:
        return 'lui %s, 0x%x' % (R[rt], imm)
    mem = {32: 'lb', 33: 'lh', 34: 'lwl', 35: 'lw', 36: 'lbu', 37: 'lhu', 38: 'lwr', 40: 'sb', 41: 'sh', 42: 'swl', 43: 'sw', 46: 'swr'}
    if op in mem:
        return '%s %s, %d(%s)' % (mem[op], R[rt], s, R[rs])
    if op in (50, 58):
        return '%s c2r%d, %d(%s)' % ('lwc2' if op == 50 else 'swc2', rt, s, R[rs])
    return 'cop%d %08x' % (op & 3, w)


def sheet(path, pictures, across=4):  # (many pictures in one, each `RGBA` array the first's size)
    h, w = pictures[0].shape[:2]
    rows = -(-len(pictures) // across)
    out = np.zeros((rows * h, across * w, 4), np.uint8)
    for i, p in enumerate(pictures):
        y, x = i // across * h, i % across * w
        out[y:y + min(h, p.shape[0]), x:x + min(w, p.shape[1])] = p[:h, :w]
    write_png(path, out)
