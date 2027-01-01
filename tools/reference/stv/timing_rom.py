#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""A program of our own in place of the ST-V's BIOS, that times what the machine does: each test is a stretch of
code run 8 times from the CPU's cache, timed with the CPU's own timer, its count left in work RAM.

  timing_rom.py rom DIR [WAITS [REGS]]       writes DIR/bios.bin (and an empty cart.bin and eeprom.bin). WAITS: what the SCU is told of the
                                        cartridge's side, both halves alike (1430: Shienryu's and Radiant Silvergun's; 1FF0: the BIOS's).
                                        REGS: another picture's registers, as mare-stv-headless --regs FRAME prints them
  timing_rom.py watch                   the words to give to --watch
  timing_rom.py compare CORE.log OURS   the two machines beside each other: cycles for one pass of a test's unit
                                        (OURS: what mare-stv-headless --bios DIR/bios.bin --watch ... prints)
"""
import struct
import sys

RESULTS = 0x06080000
WAITS = 0x1430
PASSES = 8


class Code:
    def __init__(self, at):
        self.at, self.words, self.pool, self.labels, self.fixes = at, [], [], {}, []

    def op(self, *words):
        self.words += words

    def here(self):
        return self.at + len(self.words) * 2

    def li(self, n, value):  # mov.l @(disp,pc),Rn; the value in a pool behind the code
        self.fixes.append((len(self.words), 'pool', len(self.pool)))
        self.pool.append(value)
        self.op(0xD000 | n << 8)

    def label(self, name):
        self.labels[name] = self.here()

    def branch(self, base, name, bits=8):
        self.fixes.append((len(self.words), bits, name))
        self.op(base)

    def bytes(self):
        words = list(self.words)
        if len(words) & 1:
            words.append(0x0009)
        pool = self.at + len(words) * 2
        assert pool % 4 == 0
        for i, kind, what in self.fixes:
            pc = self.at + i * 2 + 4
            if kind == 'pool':
                d = (pool + what * 4 - (pc & ~3)) // 4
                assert 0 <= d < 256
                words[i] |= d
            else:
                d = (self.labels[what] - pc) // 2
                assert -(1 << kind - 1) <= d < 1 << kind - 1
                words[i] |= d & ((1 << kind) - 1)
        return struct.pack('>%dH' % len(words), *words) + struct.pack('>%dI' % len(self.pool), *(v & 0xFFFFFFFF for v in self.pool))


NOP = 0x0009
R32, R16, R8 = 0x6312, 0x6311, 0x6310   # mov.l/w/b @r1,r3
W32, W16, W8 = 0x2122, 0x2121, 0x2120   # mov.l/w/b r2,@r1
S32, S32W = 0x6762, 0x2622              # mov.l @r6,r7 / mov.l r2,@r6
STEP = 0x315C                           # add r5,r1
HIGH, LOW, ROM = 0x06040000, 0x00200000, 0x00010000
UNCACHED = 0x20000000


# Groove on Fight's copy of a background (06074242), a half word of it: from @r1 to @r6, its two addresses and its count at @r5
COPY = [0x5352, 0x7302, 0x1532, 0x73FE, 0x5251, 0x7202, 0x1521, 0x72FE, 0x6711, 0x2671, 0x8551, 0x70FF, 0x8151, 0x8551, 0x2008, 0x8B00, NOP]


def tests():
    """name, r1, the unit's words, units a pass, other registers"""
    t = []

    def add(name, r1, unit, units=32, r5=16, r6=UNCACHED | HIGH | 0x8000):
        t.append((name, r1, unit, units, r5, r6))
    add('nop nop', HIGH, [NOP, NOP])
    add('cached read32, nop', HIGH, [R32, NOP])
    add('nop, cached read32', HIGH, [NOP, R32])
    add('two cached reads', HIGH, [R32, R32])
    add('cached read32, its use, nop nop', HIGH, [R32, 0x343C, NOP, NOP])
    add('nop, cached read32, its use, nop', HIGH, [NOP, R32, 0x343C, NOP])
    for name, base in (('work RAM', HIGH), ('low RAM', LOW), ('ROM', ROM), ('cartridge', 0x02000000)):
        u = base | UNCACHED
        add(name + ' read32, nop', u, [R32, NOP])
        add(name + ' read32, 9 nops', u, [R32] + [NOP] * 9, 12)
        add(name + ' read16, nop', u, [R16, NOP])
        add(name + ' line, add', base, [R32, STEP])
        add(name + ' line, add, 10 nops', base, [R32, STEP] + [NOP] * 10, 10)
        if base in (HIGH, LOW):
            add(name + ' write32, nop', u, [W32, NOP])
            add(name + ' write32, 3 nops', u, [W32] + [NOP] * 3, 16)
            add(name + ' write32, 13 nops', u, [W32] + [NOP] * 13, 8)
            add(name + ' write16, nop', u, [W16, NOP])
            add(name + ' cached write32, nop', base, [W32, NOP])
            add(name + ' write32, read32', u, [W32, R32])
            add(name + ' write32, read32 elsewhere', u, [W32, S32])
    for name, base in (('VDP1 RAM', 0x25C00000), ('VDP1 picture', 0x25C80000), ('VDP2 RAM', 0x25E00000), ('VDP2 colours', 0x25F00000), ('sound RAM', 0x25A00000)):
        add(name + ' read16, nop', base, [R16, NOP], 16)
        add(name + ' read32, nop', base, [R32, NOP], 16)
        add(name + ' write16, nop', base, [W16, NOP])
        add(name + ' write32, nop', base, [W32, NOP])
        add(name + ' write16, 13 nops', base, [W16] + [NOP] * 13, 8)
        add(name + ' write16, work RAM read32', base, [W16, S32])
        add(name + ' write16, 2 work RAM writes', base, [W16, S32W, S32W, NOP])
    add('VDP1 register read16, nop', 0x25D00010, [R16, NOP], 16)
    add('VDP2 register read16, nop', 0x25F80004, [R16, NOP], 16)
    add('VDP2 register write16, nop', 0x25F80070, [W16, NOP])
    add('sound register read16, nop', 0x25B00400, [R16, NOP], 16)
    add('sound register write16, nop', 0x25B00700, [W16, NOP], 16)
    add('SCU register read32, nop', 0x25FE00A4, [R32, NOP])
    add('SCU register write32, nop', 0x25FE0080, [W32, NOP])
    add('SMPC read8, nop', 0x20100061, [R8, NOP])
    add('board input read8, nop', 0x20400001, [R8, NOP])
    add("the CD's place read16, nop", 0x25890018, [R16, NOP])
    add("the CD's place read32, nop", 0x25890018, [R32, NOP])
    add('cartridge write16, nop', 0x22000000, [W16, NOP])
    add('a half word copied as Groove on Fight does', 0x02000000 | UNCACHED, COPY, 4, HIGH | 0x8000, LOW | UNCACHED)
    add('second cartridge read32, nop', 0x24000000, [R32, NOP])
    add('behind the cartridges read32, nop', 0x25000000, [R32, NOP])
    add('CPU register read8, nop', 0xFFFFFE92, [R8, NOP])
    add('CPU register read32, nop', 0xFFFFFFE0, [R32, NOP])
    add('CPU register read16, nop', 0xFFFFFEE2, [R16, NOP])
    add('CPU register write32, nop', 0xFFFFFF00, [W32, NOP])
    add('a division, its result', 0xFFFFFF04, [W32, S32], 8, r6=0xFFFFFF04)
    add('a division, 9 nops, its result', 0xFFFFFF04, [W32] + [NOP] * 9 + [S32], 8, r6=0xFFFFFF04)
    add('a division, 47 nops, its result', 0xFFFFFF04, [W32] + [NOP] * 47 + [S32], 2, r6=0xFFFFFF04)
    # (mov.l r5,@r6: the divisor; then the dividend, or its lower half)
    add('a division of 32 bits, its result', 0xFFFFFF04, [0x2652, W32, S32, NOP], 8, r6=0xFFFFFF00)
    add('a division of 64 bits, its result', 0xFFFFFF14, [0x2652, W32, S32, NOP], 8, r6=0xFFFFFF00)
    add('nop, a division of 32 bits, its result', 0xFFFFFF04, [0x2652, NOP, W32, S32], 8, r6=0xFFFFFF00)
    add('nop, a division of 64 bits, its result', 0xFFFFFF14, [0x2652, NOP, W32, S32], 8, r6=0xFFFFFF00)
    # A cached read in either half of a long word with a jump near it (all of them to what comes next)
    for name, op in (('bra', 0xA000), ('bf/s', 0x8F00), ('bt/s', 0x8D00), ('bf', 0x8B00), ('bt', 0x8900)):
        add('nop, cached read32, %s, 3 nops' % name, HIGH, [NOP, R32, op, NOP, NOP, NOP], 16)
        add('2 nops, %s, 3 nops' % name, HIGH, [NOP, NOP, op, NOP, NOP, NOP], 16)
    add('nop, bra, cached read32, nop', HIGH, [NOP, 0xA000, R32, NOP])
    add('bra, cached read32, 2 nops', HIGH, [0xA000, R32, NOP, NOP])
    add('bra over a nop, cached read32, nop', HIGH, [0xA001, R32, NOP, NOP])
    add('nop, cached read32, jump over a nop, nop', HIGH, [NOP, R32, 0xA001, NOP, NOP, NOP], 16)
    add('bt/s, cached read32, 2 nops', HIGH, [0x8D00, R32, NOP, NOP])
    add('bf/s, cached read32, 2 nops', HIGH, [0x8F00, R32, NOP, NOP])
    add('bt/s over a nop, cached read32, nop', HIGH, [0x8D01, R32, NOP, NOP])
    add('bf/s over a nop, cached read32, nop', HIGH, [0x8F01, R32, NOP, NOP])
    add('nop, work RAM write32, bra, 3 nops', HIGH | UNCACHED, [NOP, W32, 0xA000, NOP, NOP, NOP], 16)
    add('cached read32, bra, 2 nops', HIGH, [R32, 0xA000, NOP, NOP])
    add('nop, cached read32, nop, bra, 2 nops', HIGH, [NOP, R32, NOP, 0xA000, NOP, NOP], 16)
    c = HIGH | 0x8000
    add('work RAM write32, cached read32', HIGH | UNCACHED, [W32, S32], r6=c)
    add('work RAM write32, nop, cached read32', HIGH | UNCACHED, [W32, NOP, S32], 20, r6=c)
    add('work RAM write32, cached read32, 6 nops', HIGH | UNCACHED, [W32, S32] + [NOP] * 6, 8, r6=c)
    add('low RAM write32, cached read32', LOW | UNCACHED, [W32, S32], r6=c)
    add('low RAM write32, 3 nops, cached read32', LOW | UNCACHED, [W32, NOP, NOP, NOP, S32], 12, r6=c)
    add('low RAM write32, 2 cached reads, 12 nops', LOW | UNCACHED, [W32, S32, S32] + [NOP] * 13, 8, r6=c)
    add('low RAM write32, CPU register read32, 14 nops', LOW | UNCACHED, [W32, S32] + [NOP] * 14, 8, r6=0xFFFFFFE0)
    add('sound RAM write16, cached read32', 0x25A00000, [W16, S32], r6=c)
    add('sound RAM write16, cached read32, 30 nops', 0x25A00000, [W16, S32] + [NOP] * 30, 4, r6=c)
    add('mul.l, sts macl', HIGH, [0x0567, 0x031A])
    add('mul.l, 4 nops, sts macl', HIGH, [0x0567] + [NOP] * 4 + [0x031A], 16)
    add('mul.l, mul.l', HIGH, [0x0567, 0x0567])
    add('dmuls.l, sts mach', HIGH, [0x356D, 0x030A])
    add('muls.w, sts macl', HIGH, [0x256F, 0x031A])
    add('mac.w twice', HIGH, [0x411F, 0x411F])
    add('mac.l twice', HIGH, [0x011F, 0x011F])
    add('bra, nop in its slot', HIGH, [0xA000, NOP])
    add('bra, two nops', HIGH, [0xA001, NOP, NOP, NOP])
    add('sett, bf not taken', HIGH, [0x0018, 0x8B00], 32)
    add('sett, bt taken over a word', HIGH, [0x0018, 0x8900, NOP, NOP], 16)
    add('sett, bt taken to an odd word', HIGH, [0x0018, 0x8902] + [NOP] * 6, 8)
    add('sett, nop, bt/s taken, nop', HIGH, [0x0018, NOP, 0x8D00, NOP], 16)
    add('tas.b, nop', HIGH, [0x411B, NOP])
    add('or.b #0,@(r0,gbr), nop', HIGH, [0xCF00, NOP])
    add('stc.l gbr,@-r1, ldc.l @r1+,gbr', HIGH | 0x100, [0x4113, 0x4117])
    return t


# SCU DMA: from, to, bytes, the address step setting; the count is until the status register says it is over
DMAS = [
    ('DMA work RAM to VDP2 RAM, 4096', HIGH, 0x05E00000, 4096, 0x101),
    ('DMA work RAM to VDP2 colours, 1024', HIGH, 0x05F00000, 1024, 0x101),
    ('DMA work RAM to VDP1 RAM, 4096', HIGH, 0x05C00000, 4096, 0x101),
    ('DMA work RAM to sound RAM, 1024', HIGH, 0x05A00000, 1024, 0x101),
    ('DMA cartridge to work RAM, 4096', 0x02000000, HIGH, 4096, 0x101),
    ('DMA cartridge to VDP1 RAM, 4096', 0x02000000, 0x05C00000, 4096, 0x101),
    ('DMA cartridge to VDP2 RAM, 4096', 0x02000000, 0x05E00000, 4096, 0x101),
    ('DMA VDP2 RAM to work RAM, 1024', 0x05E00000, HIGH, 1024, 0x101),
    ('DMA work RAM to VDP2 RAM, 64', HIGH, 0x05E00000, 64, 0x101),
]


# ... and a CPU that works while a DMA runs: the time for 64 of these after the start
DURING = [
    ('64 work RAM reads in a DMA work RAM to VDP1', HIGH, 0x05C00000, R32, HIGH | UNCACHED | 0x8000),
    ('64 work RAM reads in a DMA work RAM to sound', HIGH, 0x05A00000, R32, HIGH | UNCACHED | 0x8000),
    ('64 work RAM reads in a DMA cartridge to VDP1', 0x02000000, 0x05C00000, R32, HIGH | UNCACHED | 0x8000),
    ('64 work RAM reads in a DMA cartridge to work RAM', 0x02000000, HIGH, R32, HIGH | UNCACHED | 0x8000),
    ('64 VDP2 writes in a DMA cartridge to work RAM', 0x02000000, HIGH, W16, 0x25E00000),
    ('64 VDP2 writes in a DMA cartridge to VDP1', 0x02000000, 0x05C00000, W16, 0x25E00000),
    ('64 VDP2 writes in a DMA work RAM to VDP1', HIGH, 0x05C00000, W16, 0x25E00000),
    ('64 low RAM reads in a DMA work RAM to VDP1', HIGH, 0x05C00000, R16, LOW | UNCACHED),
]


# ... and both CPUs at work: what the second does over and over while the first is timed. (Name, its address, the unit, how many)
COMMAND, READY = UNCACHED | 0x06002100, UNCACHED | 0x06002104
LOADS = [
    ('nops', HIGH, [NOP, NOP], 32),
    ('work RAM reads', UNCACHED | HIGH | 0x4000, [R32, NOP], 32),
    ('work RAM writes', UNCACHED | HIGH | 0x4000, [W32, NOP], 32),
    ('work RAM lines', HIGH | 0x4000, [R32, STEP], 32),
    ('a game\'s waiting', UNCACHED | HIGH | 0x4000, [0x6362, 0x7301, 0x2632, 0x6712, 0x2778, NOP, NOP, NOP], 8),
    ('low RAM reads', UNCACHED | LOW | 0x4000, [R16, NOP], 32),
    ('cartridge reads', UNCACHED | 0x02004000, [R32, NOP], 32),
]


# With the picture on, the VDP2 reads its RAM itself: three layers as Shienryu's first stage has them (its registers)
VIDEO = 'video'
VIDEO_REGISTERS = (
    (0x0, 0x8010), (0xE, 0x1000), (0x10, 0x4455), (0x12, 0x66FF), (0x14, 0xFFFF), (0x16, 0xFFFF), (0x18, 0x2273),
    (0x1A, 0x11), (0x1C, 0xFFFF), (0x1E, 0xFFFF), (0x20, 0xF), (0x28, 0x101), (0x2A, 0x1), (0x36, 0x800C),
    (0x3C, 0x3111), (0x40, 0x3030), (0x42, 0x3030), (0x44, 0x3434), (0x46, 0x3434), (0x48, 0x3838), (0x4A, 0x3838),
    (0x4C, 0x3E3E), (0x4E, 0x3E3E), (0x70, 0x458), (0x74, 0x14), (0x78, 0x1), (0x7C, 0x1), (0x80, 0xE), (0x84, 0xA),
    (0x88, 0x1), (0x8C, 0x1), (0x92, 0x5), (0x98, 0x101), (0xC4, 0x27E), (0xC6, 0x1DE), (0xD0, 0x303), (0xD2, 0x303),
    (0xD4, 0x303), (0xE0, 0x2027), (0xE4, 0x3210), (0xE6, 0x40), (0xEC, 0x42), (0xF0, 0x506), (0xF2, 0x304),
    (0xF4, 0x102), (0xF6, 0x101), (0xF8, 0x204), (0xFA, 0x701), (0x100, 0x400), (0x102, 0xC08), (0x104, 0x1410),
    (0x106, 0x1C18), (0x110, 0x77), (0x114, 0xFFE7), (0x116, 0xFFE7), (0x118, 0xFFE7),
)


def pairs():
    out = []
    u = UNCACHED | HIGH
    for load in range(len(LOADS)):
        for name, r1, unit, units in (('work RAM read32, nop', u, [R32, NOP], 32), ('work RAM read32, 9 nops', u, [R32] + [NOP] * 9, 12), ('work RAM write32, nop', u, [W32, NOP], 32),
                                      ('work RAM write32, 13 nops', u, [W32] + [NOP] * 13, 8), ('work RAM line, add', HIGH, [R32, STEP], 32), ('low RAM read16, nop', UNCACHED | LOW, [R16, NOP], 32),
                                      ('cartridge read32, nop', UNCACHED | 0x02000000, [R32, NOP], 16), ('VDP2 RAM write16, nop', 0x25E00000, [W16, NOP], 32)):
            out.append((name + ' / ' + LOADS[load][0], r1, unit, units, 16, UNCACHED | HIGH | 0x8000, load))
    # (Shienryu's loading: a byte from the cartridge, to where it goes)
    copy = [0x6314, 0x4C15, 0x2630, NOP, NOP, NOP]  # mov.b @r1+,r3; cmp/pl r12; mov.b r3,@r6
    for load in (0, 4, 2):
        for name, target in (('low RAM', LOW | 0x8000), ('work RAM', HIGH | 0x8000), ('VDP2 RAM', 0x25E00000), ('sound RAM', 0x25A00000)):
            out.append(('cartridge bytes to %s / %s' % (name, LOADS[load][0]), UNCACHED | 0x02000000, copy, 16, 16, target, load))
        out.append(('cartridge read8, nop / ' + LOADS[load][0], UNCACHED | 0x02000000, [R8, NOP], 16, 16, UNCACHED | HIGH | 0x8000, load))
    vram, colors = 0x25E00000, 0x25F00000
    for name, r1, unit, units in (('VDP2 RAM write16, nop', vram, [W16, NOP], 32), ('VDP2 RAM write32, nop', vram, [W32, NOP], 32), ('VDP2 RAM write16, 13 nops', vram, [W16] + [NOP] * 13, 8),
                                  ('VDP2 RAM read16, nop', vram, [R16, NOP], 16), ('VDP2 RAM read32, nop', vram, [R32, NOP], 16), ('VDP2 RAM bank B write16, nop', vram | 0x40000, [W16, NOP], 32),
                                  ('VDP2 RAM bank B read16, nop', vram | 0x40000, [R16, NOP], 16), ('VDP2 colours write16, nop', colors, [W16, NOP], 32), ('VDP2 colours read16, nop', colors, [R16, NOP], 16),
                                  ('VDP2 RAM write32, work RAM read32', vram, [W32, S32], 32)):
        out.append((name + ' / the picture on', r1, unit, units, 16, UNCACHED | HIGH | 0x8000, VIDEO))
    # (Radiant Silvergun's loading, 0605EE14 and 0605EE6A: copies from low work RAM, through the cache)
    for name, unit in (('long words', [0x6766, 0x2172, 0x7104, NOP, NOP, NOP]), ('half words', [0x6765, 0x2171, 0x7102, NOP, NOP, NOP, NOP, NOP, NOP, NOP])):
        for where, target in (('bank A', vram), ('bank B', vram | 0x40000), ('low RAM', LOW | 0x80000)):
            out.append(('low RAM to %s, %s / the picture on' % (where, name), target, unit, 16, 16, LOW | 0x10000, VIDEO))
    return out


def command(kind, points=(), mode=0, color=0x8000, source=0x4000, size=0, gouraud=0):
    xy = [v & 0xFFFF for p in points for v in p] + [0] * (8 - 2 * len(points))
    return struct.pack('>16H', kind, 0, mode, color, source // 8, size, *xy, gouraud // 8, 0)


def box(x, y, w, h):
    return ((x, y), (x + w - 1, y), (x + w - 1, y + h - 1), (x, y + h - 1))


# The CPU's own DMA, a unit at a time in turns with the CPU: from, to, how many, the channel's control word (0x5601 16 bits,
# 0x5A01 32 bits, 0x5E01 16 bytes), and 64 of what the CPU does meanwhile (its time is what counts then; None: the DMA's)
def cpu_dmas():
    work, vdp2, colors, vdp1, cart, low = UNCACHED | HIGH, 0x25E00000, 0x25F00000, 0x25C00000, 0x22000000, UNCACHED | LOW
    out = [('CPU DMA %s, %d' % (name, count), source, target, count, control, None, 0) for name, source, target, count, control in (
        ('16 bits, work RAM to VDP2 RAM', work, vdp2, 256, 0x5601), ('16 bits, work RAM to colours', work, colors, 256, 0x5601), ('16 bits, work RAM to work RAM', work, work | 0x8000, 256, 0x5601),
        ('32 bits, work RAM to VDP2 RAM', work, vdp2, 128, 0x5A01), ('32 bits, cartridge to VDP1 RAM', cart, vdp1, 128, 0x5A01), ('32 bits, cartridge to VDP2 RAM', cart, vdp2, 128, 0x5A01),
        ('32 bits, work RAM to work RAM', work, work | 0x8000, 128, 0x5A01), ('32 bits, low RAM to VDP1 RAM', low, vdp1, 128, 0x5A01), ('16 bytes, low RAM to VDP2 RAM', low, vdp2, 128, 0x5E01),
        ('16 bytes, low RAM to work RAM', low, work | 0x8000, 128, 0x5E01), ('16 bytes, work RAM to low RAM', work, low | 0x8000, 128, 0x5E01), ('16 bytes, work RAM to VDP2 RAM', work, vdp2, 128, 0x5E01))]
    for name, source, target, count, control in (('16 bits, work RAM to colours', work, colors, 256, 0x5601), ('16 bytes, low RAM to VDP2 RAM', low, vdp2, 128, 0x5E01), ('32 bits, cartridge to VDP1 RAM', cart, vdp1, 128, 0x5A01)):
        for what, op, r5 in (('work RAM reads', R32, work | 0x9000), ('work RAM writes', W32, work | 0x9000), ('VDP2 writes', W16, vdp2 | 0x4000), ('cached reads', R32, HIGH | 0x9000)):
            out.append(('64 %s in a CPU DMA %s' % (what, name), source, target, count, control, op, r5))
    # (r4: a cached address; r5: the same RAM, uncached. What stands between the writes in a game.)
    write, hit = 0x2522, 0x6342
    for what, unit, times in (('a write, a cached read, 6 nops', [write, hit] + [NOP] * 6, 8), ('a write, 40 nops', [write] + [NOP] * 40, 2), ('a write, 2 cached reads, 40 nops', [write, hit, hit] + [NOP] * 40, 2),
                              ('2 writes, 80 nops', [write, write] + [NOP] * 80, 1), ('a write, cached read, nop, a write, 80 nops', [write, hit, NOP, write] + [NOP] * 80, 1), ('an uncached read, 40 nops', [0x6352] + [NOP] * 40, 2)):
        out.append(('%d times %s in a CPU DMA 16 bytes, low RAM to VDP2 RAM' % (times, what), low, vdp2, 128, 0x5E01, unit * times, work | 0x9000))
    # ... the same with the second CPU at work
    out = [d + (None,) for d in out]
    for load in (4, 1):
        for d in out[:len(out) // 2 * 2]:
            if d[0] in ('CPU DMA 16 bytes, low RAM to VDP2 RAM, 128', 'CPU DMA 16 bits, work RAM to colours, 256') or 'in a CPU DMA 16 bytes' in d[0] and d[7] is None:
                out.append((d[0] + ' / ' + LOADS[load][0],) + d[1:7] + (load,))
    for name, source, target, count, control in (('16 bits, work RAM to VDP2 RAM', work, vdp2, 256, 0x5601), ('16 bits, work RAM to colours', work, colors, 256, 0x5601), ('32 bits, work RAM to VDP2 RAM', work, vdp2, 128, 0x5A01),
                                                 ('16 bytes, low RAM to VDP2 RAM', low, vdp2, 128, 0x5E01), ('16 bytes, low RAM to VDP2 RAM bank B', low, vdp2 | 0x40000, 128, 0x5E01), ('16 bytes, work RAM to VDP2 RAM', work, vdp2, 128, 0x5E01)):
        out.append(('CPU DMA %s, %d / the picture on' % (name, count), source, target, count, control, None, 0, VIDEO))
    # A game's loading: Virtua Fighter Kids copies 256 KB from its cartridge so, with an interrupt every line meanwhile
    load = '16 bytes, cartridge to low RAM'
    out.append(('CPU DMA %s, 128' % load, cart, low | 0x8000, 128, 0x5E01, None, 0, None))
    out.append(('CPU DMA 32 bits, cartridge to low RAM, 128', cart, low | 0x8000, 128, 0x5A01, None, 0, None))
    out.append(('CPU DMA 16 bytes, cartridge to work RAM, 128', cart, work | 0x8000, 128, 0x5E01, None, 0, None))
    for what, op in (('work RAM reads', R32), ('work RAM writes', W32)):
        out.append(('64 %s in a CPU DMA %s' % (what, load), cart, low | 0x8000, 512, 0x5E01, op, work | 0x9000, None))
    out.append(('64 cached reads in a CPU DMA %s' % load, cart, low | 0x8000, 512, 0x5E01, R32, HIGH | 0x9000, None))
    out.append(('64 SCU writes in a CPU DMA %s' % load, cart, low | 0x8000, 512, 0x5E01, W32, 0x25FE0090, None))
    return out


# VDP1: lists of commands, and the time until the chip says it has drawn them. (Colour modes, in bits 3-5 of the
# mode: 0 16 colours, 4 256 colours, 5 RGB; the texture is all one dot that is not transparent, unless said.)
def drawings():
    sprite = lambda w, h: (w // 8) << 8 | h
    out = [('nothing', []), ('32 local origins', [command(10)] * 32)]
    for w, h in ((8, 8), (16, 16), (64, 64), (128, 64), (64, 128), (256, 128)):
        out.append(('sprite %dx%d, 16 colours' % (w, h), [command(0, ((0, 0),), 0, size=sprite(w, h))]))
    for mode, name in ((4 << 3, '256 colours'), (5 << 3, 'RGB'), (3, '16 colours, half transparent'), (4, '16 colours, shaded'), (0x100, '16 colours, mesh'), (0x80, '16 colours, no end codes')):
        out.append(('sprite 64x64, ' + name, [command(0, ((0, 0),), mode, size=sprite(64, 64), gouraud=0x3000)]))
    out += [
        ('sprite 64x64, transparent dots', [command(0, ((0, 0),), 0, source=0x60000, size=sprite(64, 64))]),
        ('sprite 64x64 off the screen', [command(0, ((400, 0),), 0, size=sprite(64, 64))]),
        ('sprite 64x64 half off the right', [command(0, ((288, 0),), 0, size=sprite(64, 64))]),
        ('sprite 64x64 half off the left', [command(0, ((-32, 0),), 0, size=sprite(64, 64))]),
        ('sprite 64x64 mirrored', [command(0x10, ((0, 0),), 0, size=sprite(64, 64))]),
        ('16 sprites 16x16', [command(0, ((i * 16, 0),), 0, size=sprite(16, 16)) for i in range(16)]),
        ('scaled sprite 64x64 to 64x64', [command(1, box(0, 0, 64, 64), 0, size=sprite(64, 64))]),
        ('scaled sprite 64x64 to 128x128', [command(1, box(0, 0, 128, 128), 0, size=sprite(64, 64))]),
        ('scaled sprite 64x64 to 32x32', [command(1, box(0, 0, 32, 32), 0, size=sprite(64, 64))]),
        ('distorted sprite 64x64 to 64x64', [command(2, box(0, 0, 64, 64), 0, size=sprite(64, 64))]),
        ('distorted sprite 64x64, turned', [command(2, ((64, 0), (128, 64), (64, 128), (0, 64)), 0, size=sprite(64, 64))]),
        ('polygon 64x64', [command(4, box(0, 0, 64, 64), 0xC0)]),
        ('polygon 128x64', [command(4, box(0, 0, 128, 64), 0xC0)]),
        ('polygon 64x64, turned', [command(4, ((64, 0), (128, 64), (64, 128), (0, 64)), 0xC0)]),
        ('polygon 64x64, half transparent', [command(4, box(0, 0, 64, 64), 0xC3)]),
        ('polygon 64x64, shaded', [command(4, box(0, 0, 64, 64), 0xC4, gouraud=0x3000)]),
        ('polygon 256x200', [command(4, box(0, 0, 256, 200), 0xC0)]),
        ('polyline 64x64', [command(5, box(0, 0, 64, 64), 0xC0)]),
        ('line, 64 dots', [command(6, ((0, 0), (63, 0)), 0xC0)]),
    ]
    # The chip's high speed shrink (0x1000 of the mode), shapes smaller than their texture, turned, and across the screen's edges
    turned = lambda x, y, r: ((x, y - r), (x + r, y), (x, y + r), (x - r, y))
    tall = sprite(64, 64)
    for mode, name in ((0x80, ''), (0x1080, ', fast shrink')):
        out += [('scaled sprite 64x64 to %dx%d%s' % (w, h, name), [command(1, box(0, 0, w, h), mode, size=tall)]) for w, h in ((48, 64), (32, 64), (16, 64), (64, 16))]
        out += [('distorted sprite 64x64 to %dx%d%s' % (w, h, name), [command(2, box(0, 0, w, h), mode, size=tall)]) for w, h in ((48, 64), (16, 64), (64, 16))]
        out += [('distorted sprite 64x64, turned, radius %d%s' % (r, name), [command(2, turned(100, 100, r), mode, size=tall)]) for r in (8, 24, 40)]
        out += [('distorted sprite 64x64, turned, radius 40, across the %s%s' % (side, name), [command(2, turned(x, y, 40), mode, size=tall)]) for side, x, y in (('left', 0, 100), ('right', 319, 100), ('top', 100, 0), ('bottom', 100, 223))]
    out += [
        ('16 sprites 8x8, shaded, colours from a table', [command(2, box(i * 16, 0, 8, 8), 0x8C, 0x600, size=sprite(8, 8), gouraud=0x3000) for i in range(16)]),
        ('16 sprites 8x8, colours from a table', [command(2, box(i * 16, 0, 8, 8), 0x88, 0x600, size=sprite(8, 8)) for i in range(16)]),
        ('16 sprites 8x8, shaded', [command(2, box(i * 16, 0, 8, 8), 0x84, size=sprite(8, 8), gouraud=0x3000) for i in range(16)]),
        ('16 distorted sprites 8x8', [command(2, box(i * 16, 0, 8, 8), 0x80, size=sprite(8, 8)) for i in range(16)]),
        ('distorted sprite 64x64 to 600x64, both sides out', [command(2, box(-140, 0, 600, 64), 0x80, size=tall)]),
        ('distorted sprite 64x64 to 200x64, half off the left', [command(2, box(-100, 0, 200, 64), 0x80, size=tall)]),
        ('distorted sprite 64x64 to 200x64, half off the right', [command(2, box(220, 0, 200, 64), 0x80, size=tall)]),
        ('distorted sprite 64x64 to 64x200, half off the bottom', [command(2, box(0, 124, 64, 200), 0x80, size=tall)]),
        ('distorted sprite 64x64 to 64x200, half off the top', [command(2, box(0, -100, 64, 200), 0x80, size=tall)]),
    ]
    return out


def build():
    rom = bytearray(b'\xFF' * 0x80000)
    cursor = 0x400

    def place(code):
        nonlocal cursor
        data = code.bytes()
        rom[code.at:code.at + len(data)] = data
        cursor = (code.at + len(data) + 15) & ~15
    # The timer's count, into r12 (r11: its address)
    timer = Code(cursor)
    timer.op(0x6CB0, 0x6CCC, 0x4C18, 0x84B1, 0x600C, 0x000B, 0x2C0B)  # mov.b @r11,r12; extu.b; shll8; mov.b @(1,r11),r0; extu.b; rts; or r0,r12
    place(timer)
    loads = []
    for name, r1, unit, units in LOADS:
        d = Code(cursor)
        for n, value in ((1, r1), (2, 0), (5, 16), (6, HIGH | 0x6000), (8, COMMAND), (9, d.at)):
            d.li(n, value)
        d.label('top')
        d.op(*(unit * units))
        d.op(0x6082, 0x3900, 0x8B02)  # mov.l @r8,r0; cmp/eq r0,r9; bf out
        d.branch(0xA000, 'top', 12)
        d.op(NOP, NOP, 0x402B, NOP)  # jmp @r0
        loads.append(d.at)
        place(d)
    video = Code(cursor)
    video.li(1, 0x25F80000)
    for offset, value in VIDEO_REGISTERS:
        video.li(0, value)
        video.li(2, 0x25F80000 | offset)
        video.op(0x2201)
    for label, branch in (('shown', 0x8900), ('hidden', 0x8B00)):  # (until the picture's last line, then until its first)
        video.label(label)
        video.op(0x8512, 0xC808)  # mov.w @(4,r1),r0; tst #8,r0
        video.branch(branch, label)
    video.op(0x000B, NOP)
    place(video)
    both = pairs()
    bodies = []
    for name, r1, unit, units, r5, r6 in tests() + [p[:6] for p in both]:
        body = Code(cursor)
        body.label('top')
        body.op(*(unit * units))
        body.op(0x4E10)  # dt r14
        body.op(0x8901)  # bt out (over the bra and its slot)
        body.branch(0xA000, 'top', 12)
        body.op(NOP, 0x000B, NOP)
        bodies.append(body.at)
        place(body)
    drivers, later, last_ones = [], [], []
    others = len(DMAS) + len(DURING) + len(drawings())
    for i, (name, r1, unit, units, r5, r6, load) in enumerate([t + (None,) for t in tests()] + both):
        d = Code(cursor)
        d.op(0x4F22)  # sts.l pr,@-r15
        if load is not None:  # (the second CPU given its work, and time to begin it)
            d.li(1, COMMAND)
            d.li(0, loads[0 if load == VIDEO else load])
            d.op(0x2102)
            if load == VIDEO:
                d.li(3, video.at)
                d.op(0x430B, NOP)
            d.li(0, 500)
            d.label('begin')
            d.op(0x4010)
            d.branch(0x8B00, 'begin')
        for n, value in ((1, r1), (2, 0), (5, r5), (6, r6), (8, bodies[i]), (9, timer.at), (10, RESULTS + 4 * (i if load is None else i + others)), (11, 0xFFFFFE12), (0, HIGH | 0x7000)):
            d.li(n, value)
        d.op(0x401E, 0xE000)  # ldc r0,gbr; mov #0,r0
        # (mac's second pointer is r1 as well)
        d.op(0x480B, 0xEE01)  # jsr @r8; mov #1,r14 (once, so that it is in the cache)
        d.op(0x490B, NOP, 0x6DC3)  # jsr @r9; r13 = r12
        d.op(0xE000, NOP)
        d.op(0x480B, 0xEE00 | PASSES)
        d.op(0x490B, NOP, 0x3CD8, 0x6CCD, 0x2AC2)  # the difference, 16 bits of it, stored
        d.op(0x4F26, 0x000B, NOP)
        (drivers if load is None else last_ones if load == VIDEO else later).append(d.at)
        place(d)
    # The second CPU's start, before the first test with both
    d = Code(cursor)
    for n, value in ((1, COMMAND), (0, loads[0]), (2, 0x20100063), (3, READY)):
        d.li(n, value)
    d.op(0x2102, 0xE000, 0x2302, 0xE001, 0x2200)  # (the SMPC's busy flag, then its command 2: SSHON)
    d.li(2, 0x2010001F)
    d.op(0xE002, 0x2200)
    d.label('ready')
    d.op(0x6032, 0x8800)
    d.branch(0x8900, 'ready')
    d.op(0x000B, NOP)
    later.insert(0, d.at)
    place(d)
    runs = [d + (0, 0) for d in DMAS] + [(name, source, target, 1024, 0x101, op, r5) for name, source, target, op, r5 in DURING]
    for i, (name, source, target, count, add, op, r5) in enumerate(runs):
        d = Code(cursor)
        d.op(0x4F22)
        d.li(8, 0x25FE0000)
        for offset, value in ((0, source), (4, target), (8, count), (12, add), (20, 7)):
            d.li(0, value)
            d.op(0x1800 | offset // 4)  # mov.l r0,@(offset,r8)
        for n, value in ((1, 0x25FE007C), (2, 0x101), (3, 0x00FFFFFF), (9, timer.at), (10, RESULTS + 4 * (len(tests()) + i)), (11, 0xFFFFFE12)):
            d.li(n, value)
        for _ in range(2):  # (the first time brings the code into the cache)
            d.op(0x490B, NOP, 0x6DC3)
            d.op(0x1824)  # mov.l r2,@(16,r8): go
            d.op(NOP, NOP, NOP, NOP)
            if op:  # (r3 and r1 are the wait's: the work uses its own)
                d.li(5, r5)
                d.op(*[(op & 0xF00F) | (0x0450 if op != W16 else 0x0520)] * 64)
                d.op(0x490B, NOP, 0x3CD8, 0x6CCD, 0x2AC2)
            top = 'wait%d' % _
            d.label(top)
            d.op(0x6012, 0x2038)  # mov.l @r1,r0; tst r3,r0
            d.branch(0x8B00, top)
            if not op:
                d.op(0x490B, NOP, 0x3CD8, 0x6CCD, 0x2AC2)
        d.op(0x4F26, 0x000B, NOP)
        drivers.append(d.at)
        place(d)
    for i, (name, commands) in enumerate(drawings()):
        data = b''.join([command(9, ((0, 0), (0, 0), (319, 223))), command(10)] + commands + [command(0x8000)])
        at = cursor
        rom[at:at + len(data)] = data
        cursor = (at + len(data) + 15) & ~15
        d = Code(cursor)
        d.op(0x4F22)
        for n, value in ((1, at), (2, 0x25C00000), (3, len(data) // 4)):
            d.li(n, value)
        d.label('copy')
        d.op(0x6016, 0x2202, 0x7204, 0x4310)  # mov.l @r1+,r0; mov.l r0,@r2; add #4,r2; dt r3
        d.branch(0x8B00, 'copy')
        for n, value in ((1, 0x25D00010), (2, 0x25D00000), (9, timer.at), (10, RESULTS + 4 * (len(tests()) + len(runs) + i)), (11, 0xFFFFFE12)):
            d.li(n, value)
        d.op(0xE000, 0x8120 | 0, 0xE002, 0x8120 | 1)  # no doubled dots; the pictures stay where they are
        d.op(0x490B, NOP, 0x490B, NOP, 0x490B, NOP, 0x6DC3, 0xE001, 0x8120 | 2)  # draw
        d.op(*[NOP] * 24)
        d.label('wait')
        d.op(0x6011, 0xC802)  # mov.w @r1,r0; tst #2,r0
        d.branch(0x8900, 'wait')
        d.op(0x490B, NOP, 0x3CD8, 0x6CCD, 0x2AC2, 0x4F26, 0x000B, NOP)
        drivers.append(d.at)
        place(d)
    for i, (name, source, target, count, control, op, r5, load) in enumerate(cpu_dmas()):
        d = Code(cursor)
        d.op(0x4F22)
        if load is not None:
            d.li(1, COMMAND)
            d.li(0, loads[0 if load == VIDEO else load])
            d.op(0x2102)
            if load == VIDEO:
                d.li(3, video.at)
                d.op(0x430B, NOP)
            d.li(0, 500)
            d.label('begin')
            d.op(0x4010)
            d.branch(0x8B00, 'begin')
        for n, value in ((8, 0xFFFFFF80), (2, control), (5, r5), (4, HIGH | 0xA000), (9, timer.at), (10, RESULTS + 4 * (len(names()) - len(cpu_dmas()) + i)), (11, 0xFFFFFE12)):
            d.li(n, value)
        for again in range(2):  # (the first time brings the code into the cache)
            d.op(0x5083, 0xE000, 0x1803)  # (read, then cleared: over is over)
            for offset, value in ((0, source), (4, target), (8, count), (48, 1)):
                d.li(0, value)
                d.op(0x1800 | offset // 4)
            d.op(0x490B, NOP, 0x6DC3, 0x1823, NOP, NOP, NOP, NOP)
            if op:
                d.op(*(op if isinstance(op, list) else [(op & 0xF00F) | (0x0350 if op == R32 else 0x0520)] * 64))
                d.op(0x490B, NOP, 0x3CD8, 0x6CCD, 0x2AC2)
            d.label('wait%d' % again)
            d.op(0x5083, 0xC802)  # mov.l @(12,r8),r0; tst #2,r0
            d.branch(0x8900, 'wait%d' % again)
            if not op:
                d.op(0x490B, NOP, 0x3CD8, 0x6CCD, 0x2AC2)
        d.op(0x4F26, 0x000B, NOP)
        (drivers if load is None else last_ones if load == VIDEO else later).append(d.at)
        place(d)
    drivers += later + last_ones
    table = cursor
    rom[table:table + 4 * len(drivers)] = struct.pack('>%dI' % len(drivers), *drivers)
    cursor = (table + 4 * len(drivers) + 15) & ~15
    # The second CPU begins at the same place as the first: its bus register says which it is
    slave = Code(cursor)
    for address, value in ((0xFFFFFFE0, 0xA55A03F1), (0xFFFFFFE4, 0xA55A00FC), (0xFFFFFFE8, 0xA55A5555), (0xFFFFFFEC, 0xA55A0078), (0xFFFFFFF0, 0xA55A0008), (0xFFFFFFF8, 0xA55A0036)):
        slave.li(1, address)
        slave.li(0, value)
        slave.op(0x2102)
    slave.li(15, 0x06003000)
    slave.li(1, 0xFFFFFE92)
    slave.op(0xE011, 0x2100, NOP, NOP)
    slave.li(1, READY)
    slave.op(0xE001, 0x2102)
    slave.li(1, COMMAND)
    slave.op(0x6012, 0x402B, NOP)
    place(slave)
    start = Code(cursor)
    start.li(1, 0xFFFFFFE0)
    start.op(0x6012, 0x4019, 0xC880)  # mov.l @r1,r0; shlr8 r0; tst #0x80,r0
    start.op(0x8903)  # bt: the first CPU
    start.li(1, slave.at)
    start.op(0x412B, NOP, NOP)
    # (the bus settings are the ones the games run with)
    for address, value in ((0xFFFFFFE0, 0xA55A03F1), (0xFFFFFFE4, 0xA55A00FC), (0xFFFFFFE8, 0xA55A5555), (0xFFFFFFEC, 0xA55A0078), (0xFFFFFFF0, 0xA55A0008), (0xFFFFFFF8, 0xA55A0036),
                           (0x25FE00C4, 1), (0x25FE00B0, WAITS << 16 | WAITS), (0x25FE00B4, WAITS << 16 | WAITS), (0x25FE00B8, 0x1F)):
        start.li(1, address)
        start.li(0, value)
        start.op(0x2102)
    for first, longs, value in ((0x25C04000, 0x4000, 0x11111111), (0x25C60000, 0x1000, 0)):
        start.li(1, first)
        start.li(2, longs)
        start.li(0, value)
        start.label('fill%X' % first)
        start.op(0x2102, 0x7104, 0x4210)
        start.branch(0x8B00, 'fill%X' % first)
    start.li(1, 0xFFFFFE92)
    start.op(0xE011, 0x2100, NOP, NOP)  # purge the cache and turn it on
    start.li(4, table)
    start.li(7, len(drivers))
    start.li(8, 0)
    start.op(0x6843)
    start.li(1, 0x06001000)
    start.op(0x2182, 0x1171)  # table pointer and count, in work RAM: the tests use every register
    start.label('next')
    start.li(1, 0x06001000)
    start.op(0x6312, 0x6036)  # r3 = pointer; r0 = @r3+
    start.op(0x2132, 0x400B, NOP)
    start.li(1, 0x06001000)
    start.op(0x5011, 0x4010, 0x1101)
    start.branch(0x8B00, 'next')
    start.li(1, RESULTS - 4)
    start.op(0xE055, 0x2102)
    start.label('end')
    start.branch(0xA000, 'end', 12)
    start.op(NOP)
    place(start)
    struct.pack_into('>4I', rom, 0, start.at | UNCACHED, 0x06002000, start.at | UNCACHED, 0x06002000)
    assert cursor < 0x40000, hex(cursor)
    return bytes(rom)


def names():
    return [(n, units) for n, _, _, units, _, _ in tests()] + [(d[0], 0) for d in DMAS + DURING] + [('draw ' + n, 0) for n, _ in drawings()] + [(p[0], p[3]) for p in pairs()] + [(d[0], 0) for d in cpu_dmas()]


def last(path):
    rows = [l.replace('clocks', '').split() for l in open(path) if l[:1].isdigit()]
    rows = [r for r in rows if len(r) > len(names())]
    return [int(w, 16) for w in rows[-1][-len(names()) - 1:]]


if __name__ == '__main__':
    what = sys.argv[1] if len(sys.argv) > 1 else ''
    if what == 'rom' and len(sys.argv) in (3, 4, 5):
        WAITS = int(sys.argv[3], 16) if len(sys.argv) > 3 else WAITS
        if len(sys.argv) > 4:
            words = [int(w, 16) for l in open(sys.argv[4]) for w in l.split() if len(w) == 4 and len(l.split()) == 16]
            VIDEO_REGISTERS = tuple((2 * i, v) for i, v in enumerate(words) if v and 2 * i not in (4, 6, 8, 10))
        for name, data in (('bios', build()), ('cart', b'\0' * 65536), ('eeprom', b'\xFF' * 128)):
            open('%s/%s.bin' % (sys.argv[2], name), 'wb').write(data)
    elif what == 'watch':
        print(','.join('%08X' % (RESULTS + 4 * i) for i in range(-1, len(names()))))
    elif what == 'compare' and len(sys.argv) >= 3:
        logs = [last(p) for p in sys.argv[2:]]
        for log, path in zip(logs, sys.argv[2:]):
            if log[0] != 0x55:
                print('%s: the tests did not come to their end (%X)' % (path, log[0]))
        print('%-52s' % '' + ''.join('%10s' % n for n in ('core', 'ours', 'before')[:len(logs)]))
        for i, (name, units) in enumerate(names()):
            values = [log[i + 1] * 8 for log in logs]
            # (a pass's own loop: dt, bt, bra and its slot: 5 cycles)
            shown = [(v / PASSES - 5) / units if units else v for v in values]
            print('%-52s' % name + ''.join('%10.2f' % v for v in shown) + ('  *' if len(shown) > 1 and abs(shown[0] - shown[1]) > max(0.3, shown[0] * 0.03) else ''))
    else:
        sys.exit(__doc__)
