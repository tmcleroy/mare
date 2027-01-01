#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""A program of our own in place of the ST-V's BIOS (as timing_rom.py), that times the system controller's commands: from the
CPU's write until the busy flag is clear, and with the second CPU's start until that CPU writes its first word.

  smpc_rom.py rom DIR         writes DIR/bios.bin, cart.bin and eeprom.bin
  smpc_rom.py watch           the words to give to --watch
  smpc_rom.py show LOG...     what they say, in cycles (LOG: the core's, and what mare-stv-headless prints)
"""
import struct
import sys

from timing_rom import Code, NOP

RESULTS, MARK = 0x06080000, 0x26002100
# The timer's count, its high byte first (the chip keeps the low one for it), in r1 or r2 (and r0)
COUNT1 = [0x6190, 0x8491, 0x4118, 0x600C, 0x611D, 0x210B]
COUNT2 = [0x6290, 0x8491, 0x4218, 0x600C, 0x622D, 0x220B]
COMMANDS = [0x19, 0x1A, 0x03, 0x02, 0x03, 0x02, 0x07, 0x06, 0x19, 0x03, 0x02, 0x03, 0x02, 0x110, 0x210, 0x310, 0x310, 0x310, 0x310, 0x310, 0x310]
NAMES = {0x110: '10, the status', 0x210: '10, the controls', 0x310: '10, as the games ask'}  # (what IREG0 and IREG1 ask of it)
ROWS = [name for c in COMMANDS for name in ([NAMES.get(c, '%02X' % c)] + (['%02X, second CPU at work' % c] if c == 2 else ['(its answer)'] if c >= 0x100 else []))]


def build():
    rom = bytearray(0x80000)
    slave = Code(0x100)
    slave.li(1, MARK)
    slave.op(0xE001, 0x2102)
    slave.label('end')
    slave.branch(0xA000, 'end', 12)
    slave.op(NOP)
    pieces, at = [slave], 0x200
    for n, c in enumerate([None] + COMMANDS + [None]):
        p = Code(at)
        if n == 0:
            p.li(1, 0xFFFFFFE0)
            p.op(0x6012, 0x4019, 0xC880, 0x8903)  # which CPU is this? (timing_rom.py)
            p.li(1, slave.at | 0x20000000)
            p.op(0x412B, NOP, NOP)
            for address, value in ((0xFFFFFFE0, 0xA55A03F1), (0xFFFFFFE4, 0xA55A00FC), (0xFFFFFFE8, 0xA55A5555), (0xFFFFFFEC, 0xA55A0078), (0xFFFFFFF0, 0xA55A0008), (0xFFFFFFF8, 0xA55A0036)):
                p.li(1, address)
                p.li(0, value)
                p.op(0x2102)
            p.li(8, RESULTS | 0x20000000)
            p.li(5, 0x20100063)
            p.li(6, 0x2010001F)
            p.li(7, MARK)
            p.li(9, 0xFFFFFE12)
        elif c is None:
            p.li(1, (RESULTS - 4) | 0x20000000)
            p.op(0xE055, 0x2102)
            p.label('end')
            p.branch(0xA000, 'end', 12)
            p.op(NOP)
        else:
            p.li(3, 8000)
            p.label('settle')
            p.op(0x4310)
            p.branch(0x8B00, 'settle')
            for ireg, value in ((1, 0xFF if c == 0x310 else c == 0x110), (3, {0x210: 8, 0x310: -8}.get(c, 0)), (5, -16)):
                p.li(1, 0x20100000 | ireg)
                p.li(0, int(value))
                p.op(0x2100)
            p.op(0xE000, 0x2702, 0xE001, 0x2500, *COUNT1)  # no mark; busy; the time ...
            p.op(0xE000 | c & 0xFF, 0x2600)  # ... and off
            p.label('busy')
            p.op(0x6050, 0xC801)
            p.branch(0x8B00, 'busy')
            p.op(*COUNT2, 0x3218, 0x622D, 0x2822, 0x7804)
            if c >= 0x100:  # SR, OREG0, OREG1 and OREG31
                for reg in (0x61, 0x21, 0x23, 0x5F):
                    p.li(1, 0x20100000 | reg)
                    p.op(0x6010, 0x2800, 0x7801)
            if c == 2:
                p.li(4, 20000)
                p.label('mark')
                p.op(0x6072, 0x2008)
                p.branch(0x8B00, 'there')
                p.op(0x4410)
                p.branch(0x8B00, 'mark')
                p.label('there')
                p.op(*COUNT2, 0x3218, 0x622D, 0x2822, 0x7804)
        size = len(p.bytes())
        if n <= len(COMMANDS):  # on to the next piece
            p.li(1, 0)
            p.op(0x412B, NOP)
            size = len(p.bytes())
            at = (at + size + 15) & ~15
            p.pool[-1] = at | 0x20000000
        pieces.append(p)
    for p in pieces:
        b = p.bytes()
        rom[p.at:p.at + len(b)] = b
    struct.pack_into('>4I', rom, 0, 0x20000200, 0x06002000, 0x20000200, 0x06002000)
    return bytes(rom)


if __name__ == '__main__':
    what = sys.argv[1] if len(sys.argv) > 1 else ''
    if what == 'rom' and len(sys.argv) == 3:
        for name, data in (('bios', build()), ('cart', b'\0' * 65536), ('eeprom', b'\xFF' * 128)):
            open('%s/%s.bin' % (sys.argv[2], name), 'wb').write(data)
    elif what == 'watch':
        print(','.join('%08X' % (RESULTS + 4 * i) for i in range(-1, len(ROWS))))
    elif what == 'show' and len(sys.argv) > 2:
        logs = []
        for path in sys.argv[2:]:
            rows = [l.split() for l in open(path) if l[:1].isdigit() and len(l.split()) > len(ROWS)]
            logs.append([int(w, 16) for w in rows[-1][-len(ROWS) - 1:]])
            if logs[-1][0] != 0x55:
                print('%s: did not come to its end (%X)' % (path, logs[-1][0]))
        for i, name in enumerate(ROWS):
            print('%-28s' % name + ''.join('  %08X' % log[i + 1] if name[0] == '(' else '%10d' % (log[i + 1] * 8) for log in logs))
    else:
        sys.exit(__doc__)
