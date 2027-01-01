#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""The effects chip's programs (TMS57002) as C++: a function each, of the chip's own instructions with their words as constants.

  translate.py FOUND... OUT.cpp     FOUND: mare-zn-explore's: a line a program: its 256 words, and which of them ran"""
import os
import sys

*files, out = sys.argv[1:]
ran = {}
for f in files:
    for l in open(f).read().split('\n'):
        if l:
            image, at = l.split()
            words = tuple(int(image[i:i + 6], 16) for i in range(0, 1536, 6))
            ran.setdefault(words, set()).update(bytes.fromhex(at))
# (what differs only in words that never run is one program)
programs = sorted({tuple((a, words[a]) for a in sorted(at)) for words, at in ran.items()})
programs = [p for p in programs if not any(set(p) < set(q) for q in programs)]
t = ["// Made by translators/tms57002/translate.py from the game's effects programs. Not for the repository.", '#include "../chips/tms57002_ops.h"', '',
     'namespace mare {', 'using N = TranslatedEffects;', '']
for n, p in enumerate(programs):
    t += [f'static void Run{n}(Tms57002 &c) {{', 'again:', '    if (N::Stops(c)) { return; }', '    switch (N::At(c)) {'] + [f'    case {a}: goto E_{a};' for a, w in p]
    t += ['    default: return;', '    }']
    have = {a for a, w in p}
    for a, w in p:
        t.append(f'E_{a}: N::Do<0x{w:06X}>(c);')
        if a + 1 in have:
            t.append(f'    if (N::At(c) == {a + 1}) {{ if (N::Stops(c)) {{ return; }} goto E_{a + 1}; }}')
        t.append('    goto again;')
    t += ['}', f'static const EffectProgram::Word kWords{n}[] = {{{", ".join("{%d, 0x%06X}" % x for x in p)}}};', '']
t += ['static const EffectProgram kPrograms[] = {'] + [f'    {{Run{n}, kWords{n}, {len(p)}}},' for n, p in enumerate(programs)] + ['};']
t += [f'constexpr EffectPrograms kAll{{kPrograms, {len(programs)}}};', 'extern const EffectPrograms kEffects = kAll;', '} // namespace mare', '']
text = '\n'.join(t)
if programs and (not os.path.exists(out) or open(out).read() != text):
    open(out, 'w').write(text)
print(f'{len(programs)} programs of the TMS57002, {sum(map(len, programs))} instructions')
