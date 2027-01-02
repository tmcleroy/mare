#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""A sound processor's program as C++, an instruction at a time (cpus/ops.h says how).

  translate.py FOUND... OUT.cpp     FOUND: files of mare-zn-explore's, any number of runs of one game: the processor, then a line an
                                    instruction: its address, its bytes, and the addresses that came after it"""
import os
import sys

#        the file's word: (the class, where its instructions are, the program's name)
CPUS = {
    'mn10200': ('Mn10200', 'mn10200/ops.h', 'kMn10200Program'),
    'h8': ('H83002', 'h8/ops.h', 'kH83002Program'),
    'c76': ('M37702', 'm37702/ops.h', 'kM37702Program'),
    'm68k': ('M68K', 'm68k/ops.h', 'kM68kProgram'),
    'mcs51': ('Mcs51', 'mcs51/ops.h', 'kMcs51Program'),
}
# Where a processor runs code from RAM: put there while it runs, and perhaps changed
RAM = {'c76': (0x4000, 0xC000)}
MOST = 3  # what may come after an instruction before it is taken for a return


def main():
    *files, out = sys.argv[1:]
    code, after, bad, cpu = {}, {}, set(), None
    for f in files:
        lines = open(f).read().split('\n')
        cpu = lines[0]
        for l in lines[1:]:
            if not l:
                continue
            at, b, *next_ = l.split()
            at, b = int(at, 16), bytes.fromhex(b)
            old = code.get(at, b)
            if not (old.startswith(b) or b.startswith(old)):
                bad.add(at)
            code[at] = max(old, b, key=len)
            after.setdefault(at, set()).update(int(n, 16) for n in next_)
    for at in bad:  # (not the same in every run: not a program that stays)
        del code[at]
    name, header, program = CPUS[cpu]
    ram = {a for a in code if RAM.get(cpu, (0, 0))[0] <= a < RAM.get(cpu, (0, 0))[1]}
    order = sorted(code)
    t = ["// Made by translators/ops/translate.py from the game's sound program. Not for the repository.", f'#include "{header}"', '#include "ops.h"', '',
         'namespace mare {', f'using Cpu = {name};', f'using N = Translated<{name}>;', '', 'static void Run(Cpu &c) {', '    goto first;', 'again:',
         '    if (N::Stops(c)) { return; }', 'first:', '    switch (N::At(c)) {']
    t += [f'    case 0x{a:X}: goto E_{a:X};' for a in order]
    t += ['    default: return;', '    }']
    wanted = {n for a in order if len(after[a]) <= MOST for n in after[a] if n in code}
    for i, a in enumerate(order):
        if a in wanted:
            t.append(f'L_{a:X}: if (N::Stops(c)) {{ return; }}')
        words = f'<0x{a:X}{"".join(", 0x%02X" % b for b in code[a])}>(c)'
        t.append(f'E_{a:X}: ' + (f'if (!N::There{words}) {{ return; }}\n    ' if a in ram else '') + f'N::Do{words};')
        if len(after[a]) <= MOST:
            here = i + 1 < len(order) and order[i + 1]
            for n in sorted(after[a] & set(code), key=lambda n: n == here):
                t.append(f'    if (N::At(c) == 0x{n:X}) {{ goto L_{n:X}; }}')
        t.append('    goto again;')
    t += ['}', '']
    # The bytes, in one piece for each stretch without a hole
    every = {}
    for a in order:
        if a in ram:
            continue
        for i, b in enumerate(code[a]):
            every[a + i] = b
    pieces = []
    for a in sorted(every):
        if pieces and pieces[-1][0] + len(pieces[-1][1]) == a:
            pieces[-1][1].append(every[a])
        else:
            pieces.append((a, [every[a]]))
    t += [f'static const uint8_t kPiece{n}[] = {{{", ".join("0x%02X" % b for b in p)}}};' for n, (a, p) in enumerate(pieces)]
    t += [f'static const Program<{name}>::Piece kPieces[] = {{'] + [f'    {{0x{a:X}, {len(p)}, kPiece{n}}},' for n, (a, p) in enumerate(pieces)] + ['};']
    t += [f'constexpr Program<{name}> kProgram{{Run, kPieces, {len(pieces)}}};', f'extern const Program<{name}> {program} = kProgram;', '} // namespace mare', '']
    text = '\n'.join(t)
    if not os.path.exists(out) or open(out).read() != text:
        open(out, 'w').write(text)
    print(f'{len(code)} instructions of the {name}' + (f', {len(ram)} of them in RAM' if ram else '') + (f', {len(bad)} left out: they change' if bad else ''))


main()
