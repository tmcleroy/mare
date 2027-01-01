#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE, after cps2recomp's tools/recompz80.py.
"""A sound board's Z80 program as C++ (cpus/z80/native_z80.h says how it is entered and left).

  translate.py PROGRAM ENTRIES OUT.cpp     PROGRAM: the ROM's part that is always in place; ENTRIES: the addresses it ran at

From the reset, the two interrupts and those addresses every instruction that jumps and calls lead to is translated, one by one."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import z80


def main():
    program, entries, out = sys.argv[1:]
    mem = open(program, 'rb').read()
    work = [0x0000, 0x0038, 0x0066] + [int(w, 16) for w in open(entries).read().split()]
    insns = {}
    while work:
        at = work.pop()
        while at < len(mem) and at not in insns:
            i = insns[at] = z80.decode(mem, at)
            if i.target is not None:
                work.append(i.target)
            if i.flow in ('branch', 'return', 'jump', 'stop'):
                break
            at += i.length  # (a call comes back; a halt and an ei go on)
    t = ['// Made by translators/z80/translate.py from the game\'s sound program. Not for the repository.', '#include "native_z80.h"', '',
         'using mare::Z80;', '', 'static void Program(Z80 &c) {', 'again:', '    switch (c.pc) {']
    t += [f'    case 0x{a:04X}: goto L_{a:04X};' for a in sorted(insns)]
    t += ['    default: return;', '    }']

    def go(to):
        return f'goto L_{to:04X};' if to in insns else f'{{ c.pc = 0x{to:04X}; return; }}'

    order = sorted(insns)
    for n, a in enumerate(order):
        i = insns[a]
        after = a + i.length & 0xFFFF
        falls = n + 1 < len(order) and order[n + 1] == after
        t.append(f'    Z80_AT(L_{a:04X}, 0x{a:04X}) // {i.text}')
        if i.interp:
            t += [f'    c.Interpret(0x{a:04X});', '    goto again;']
            continue
        t += ['    {', f'        c.OpcodeFetches({i.refresh});'] + ['        ' + l for l in i.lines]
        push = [f'c.Push(0x{after:04X});'] if i.flow in ('call', 'ccall') else []
        f = i.flow
        if f in ('cond', 'djnz', 'repeat', 'cret', 'ccall'):
            cond = {'djnz': '--c.r[0]', 'repeat': 'again'}.get(f) or i.cond
            t.append(f'        if ({cond}) {{')
            t += ['            ' + l for l in (['c.pc = c.Pop();'] if f == 'cret' else push)]
            t.append(f'            c.cycles += {i.taken};')
            t.append('            ' + ('goto again;' if f == 'cret' else go(a if f == 'repeat' else i.target)))
            t.append('        }')
        t.append(f'        c.cycles += {i.cycles};')
        if f in ('branch', 'call'):
            t += ['        ' + l for l in push] + ['        ' + go(i.target)]
        elif f in ('return', 'jump'):
            # (retn: interrupts may be on again, and one waiting is taken now)
            t += ['        c.pc = to;', '        return;' if any('iff1' in l for l in i.lines) else '        goto again;']
        elif f == 'end':  # (the run loop comes first)
            t += [f'        c.pc = 0x{after:04X};', '        return;']
        elif not falls:
            t.append('        ' + go(after))
        t.append('    }')
    t += ['}', '', 'namespace mare {', 'extern void (*const kZ80Program)(Z80 &c) = Program;', '} // namespace mare', '']
    text = '\n'.join(t)
    if not os.path.exists(out) or open(out).read() != text:
        open(out, 'w').write(text)
    print(f'{len(insns)} instructions of the Z80, {sum(i.interp for i in insns.values())} left to the interpreter')


main()
