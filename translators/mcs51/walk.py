#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""An 8051's program, all of it that can be reached, as translators/ops/translate.py wants it: a line an instruction, its address, its bytes,
and the addresses that can come after it.

  walk.py PROGRAM OUT FOUND...     FOUND: the addresses it ran at (a line each), for what is jumped to through the stack or a table"""
import sys

# How long each instruction is, by its opcode
LENGTH = [1] * 256
for op in range(256):
    low, high = op & 15, op >> 4
    if low == 1:
        LENGTH[op] = 2
    elif low == 5:
        LENGTH[op] = {7: 3, 8: 3, 10: 1, 11: 3, 13: 3}.get(high, 2)
    elif low == 4:
        LENGTH[op] = {0: 1, 1: 1, 2: 2, 3: 2, 4: 2, 5: 2, 6: 2, 7: 2, 9: 2, 11: 3}.get(high, 1)
    elif low >= 6:
        LENGTH[op] = {7: 2, 8: 2, 10: 2, 11: 3}.get(high, 2 if high == 13 and low >= 8 else 1)
for op, n in {0x02: 3, 0x12: 3, 0x10: 3, 0x20: 3, 0x30: 3, 0x40: 2, 0x50: 2, 0x60: 2, 0x70: 2, 0x80: 2, 0x90: 3, 0xA0: 2, 0xB0: 2, 0xC0: 2, 0xD0: 2, 0x42: 2, 0x52: 2, 0x62: 2, 0x72: 2, 0x82: 2,
              0x92: 2, 0xA2: 2, 0xB2: 2, 0xC2: 2, 0xD2: 2, 0x43: 3, 0x53: 3, 0x63: 3}.items():
    LENGTH[op] = n
RETURNS = (0x22, 0x32, 0x73)  # (and jmp @a+dptr: where to is not in the instruction)


def After(rom, at):
    """(where it can go next, whether that is all there is to know)"""
    op, n = rom[at], LENGTH[rom[at]]
    on = at + n & 0xFFFF
    if op in RETURNS:
        return [], False
    if op in (0x02, 0x12):
        return [rom[at + 1] << 8 | rom[at + 2]], True
    if op & 15 == 1:
        return [on & 0xF800 | (op >> 5) << 8 | rom[at + 1]], True
    far = rom[at + n - 1]
    to = on + (far - 256 if far > 127 else far) & 0xFFFF
    if op == 0x80:
        return [to], True
    if op in (0x10, 0x20, 0x30, 0x40, 0x50, 0x60, 0x70, 0xD5) or 0xB4 <= op <= 0xBF or 0xD8 <= op <= 0xDF:
        return [on, to], True
    return [on], True


def main():
    program, out, *found = sys.argv[1:]
    rom = open(program, 'rb').read()
    work = [0, 3, 0x0B, 0x13, 0x1B] + [int(w, 16) for f in found for w in open(f).read().split()]
    code = {}
    while work:
        at = work.pop()
        if at in code or at + LENGTH[rom[at]] > len(rom) if at < len(rom) else True:
            continue
        after, known = After(rom, at)
        code[at] = (rom[at:at + LENGTH[rom[at]]], after if known else [])
        work += after
        if rom[at] == 0x12 or rom[at] & 0x1F == 0x11:  # (a call comes back)
            work.append(at + LENGTH[rom[at]])
    with open(out, 'w') as f:
        f.write('mcs51\n')
        for at in sorted(code):
            f.write(' '.join([f'{at:x}', code[at][0].hex(), *(f'{a:x}' for a in code[at][1])]) + '\n')


main()
