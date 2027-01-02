#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""A Z80's program with code in switched banks, as C++ (translate.py's is for one that is always in place; cpus/z80/native_z80.h says how
a program is entered and left).

  banked.py PROGRAM HEADER NAME OUT.cpp FOUND...     PROGRAM: the ROM, 16 KiB a bank, the first two also at 0000 to 7FFF; HEADER, NAME:
                                                     what the board calls the program; FOUND: the addresses it ran at (a line each: an
                                                     address, or BANK:ADDRESS for one at 8000 to BFFF)

A function for each 4 KiB of what is always there and of each bank (a compiler takes minutes over one of 30,000 instructions), and a loop
that calls the one the program counter is in until time is up. A jump inside a function is a goto; one out of it goes through the loop, and so
does what follows an `out` in a bank that has switched itself away.
From the reset, the interrupts and the addresses found, all that jumps and calls lead to is translated; a call from the fixed part into a bank
says nothing of which bank, so those are only the ones found."""
import os
import sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import z80

BANK = 0x4000
PIECE = 12 # (bits of an address within a function)


def main():
    program, header, name, out, *found = sys.argv[1:]
    rom = open(program, 'rb').read()
    banks = len(rom) // BANK
    fixed = rom[:0x8000]
    entries, outside = {(None, 0x0000), (None, 0x0038), (None, 0x0066)}, set()
    for file in found:
        for line in open(file).read().split():
            bank, _, at = line.rpartition(':')
            at, bank = int(at, 16), int(bank) % banks if bank else None
            if at >= 0xC000:
                outside.add(at)
            else:
                entries.add((bank, at))
    # (each region's memory as the processor sees it while it runs there; nothing past the region's end)
    memory = {None: fixed, **{b: fixed + rom[b * BANK:(b + 1) * BANK] for b in range(banks)}}
    region = lambda here, at: None if at < 0x8000 else here if at < 0xC000 else 'ram'
    code = {}
    work, unsure = list(entries), set()
    while work:
        here, at = work.pop()
        insns = code.setdefault(here, {})
        while at not in insns:
            if at >= len(memory[here]) or region(here, at) != here:
                break
            i = insns[at] = z80.decode(memory[here], at, ports=True)
            if i.target is not None:
                to = region(here, i.target)
                if to is None and i.target >= 0x8000:
                    unsure.add(i.target)  # (from the fixed part into whatever bank is there)
                elif to != 'ram':
                    work.append((to, i.target))
            if i.flow in ('branch', 'return', 'jump', 'stop'):
                break
            at += i.length
    t = ["// Made by translators/z80/banked.py from the game's program. Not for the repository.", '#include "native_z80.h"', f'#include "{header}"', '', 'using mare::Z80;', '']
    left = 0
    cases = []
    for here in sorted(code, key=lambda b: -1 if b is None else b):
        insns = code[here]
        left += sum(i.interp for i in insns.values())
        for piece in sorted({a >> PIECE for a in insns}):
            called = f'Fixed{piece:X}' if here is None else f'Bank{here}_{piece:X}'
            t += Function(called, here, {a: i for a, i in insns.items() if a >> PIECE == piece})
            cases.append((here, f'case 0x{(0 if here is None else here << 4) | piece:X}: {called}(c); break;'))
    t += ['static void Program(Z80 &c) {', '    while (c.cycles < c.budget) {', '        const uint64_t from = c.cycles;', '        switch (c.pc >> 12 | (c.pc & 0x8000 ? c.bank << 4 : 0)) {'] + ['        ' + line for _, line in cases]
    t += ['        default: return;', '        }',
          '        if (c.cycles == from) { return; } // (not translated)', '    }', '}', '']
    space, _, constant = name.rpartition('::')
    t += [f'namespace {space} {{', f'extern const ::{space}::Program {constant} = ::Program;', f'}} // namespace {space}', '']
    text = '\n'.join(t)
    if not os.path.exists(out) or open(out).read() != text:
        open(out, 'w').write(text)
    print(f'{constant}: {sum(map(len, code.values()))} instructions, {len(code) - 1} banks, {left} left to the interpreter'
          + (f'; {len(outside)} run in RAM and are not translated' if outside else ''))


def Function(name, here, insns):
    t = [f'static void {name}(Z80 &c) {{', 'again:', '    switch (c.pc) {']
    order = sorted(insns)
    t += [f'    case 0x{a:04X}: goto L_{a:04X};' for a in order]
    t += ['    default: return;', '    }']

    def go(to):
        return f'goto L_{to:04X};' if to in insns else f'{{ c.pc = 0x{to:04X}; return; }}'

    # (the processor's own loop comes next, not ours: an interrupt may be taken, or must wait for one instruction more)
    leave = 'c.budget = 0; return;'
    for n, a in enumerate(order):
        i = insns[a]
        after = a + i.length & 0xFFFF
        falls = n + 1 < len(order) and order[n + 1] == after
        t.append(f'    Z80_AT(L_{a:04X}, 0x{a:04X}) // {i.text}')
        if i.interp:
            t += ['    c.pc = 0x%04X;' % a, '    return;']  # (the processor's loop does it, and counts it as its own)
            continue
        t += ['    {', f'        c.OpcodeFetches({i.refresh});'] + ['        ' + l for l in i.lines]
        push = [f'c.Push(0x{after:04X});'] if i.flow in ('call', 'ccall') else []
        f = i.flow
        switches = here is not None and any('bus.Out' in l or 'BlockOut' in l for l in i.lines)
        if f in ('cond', 'djnz', 'repeat', 'cret', 'ccall'):
            cond = {'djnz': '--c.r[0]', 'repeat': 'again'}.get(f) or i.cond
            t.append(f'        if ({cond}) {{')
            t += ['            ' + l for l in (['c.pc = c.Pop();'] if f == 'cret' else push)]
            t.append(f'            c.cycles += {i.taken};')
            to = a if f == 'repeat' else i.target
            t.append('            ' + ('goto again;' if f == 'cret' else f'c.pc = 0x{to:04X}; return;' if switches else go(to)))
            t.append('        }')
        t.append(f'        c.cycles += {i.cycles};')
        if f in ('branch', 'call'):
            t += ['        ' + l for l in push] + ['        ' + go(i.target)]
        elif f in ('return', 'jump'):
            t += ['        c.pc = to;', '        ' + (leave if any('iff1' in l for l in i.lines) else 'goto again;')]
        elif f == 'end':
            t += [f'        c.pc = 0x{after:04X};', '        ' + leave]
        else:
            if switches:
                t.append(f'        if (c.bank != {here}) {{ c.pc = 0x{after:04X}; return; }}')
            if not falls:
                t.append('        ' + go(after))
        t.append('    }')
    return t + ['}', '']


main()
