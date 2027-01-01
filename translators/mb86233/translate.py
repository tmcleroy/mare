#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""The TGP's program as C++, an instruction at a time (cpus/mb86233/native.h says how).

  translate.py FOUND... OUT_FOLDER   FOUND: files of mare-model2-explore's, a word a line; every run's must be the same"""
import os
import sys

SPAN = 64  # (as native.cpp has it: the compiler takes 25 times as long for 256)
FILES = 4


def main():
    *files, out = sys.argv[1:]
    texts = {open(f).read() for f in files}
    assert len(texts) == 1, 'the game sends more than one program'
    words = [int(x, 16) for x in texts.pop().split()]
    note = "// Made by translators/mb86233/translate.py from the game's program. Not for the repository.\n"
    spans = range(0, len(words), SPAN)
    for part in range(FILES):
        t = [note + '#include "mb86233/native_code.h"', '', 'namespace mare {', 'using N = Mb86233Code;', '']
        for s in spans[part::FILES]:
            end = min(s + SPAN, len(words))
            t += [f'void TgpRun_{s:X}(Mb86233 &c) {{', 'again:', '    switch (c.pc) {'] + [f'    case 0x{a:X}: goto L_{a:X};' for a in range(s, end)] + ['    default: return;', '    }']
            for a in range(s, end):
                op = words[a]
                t.append(f'L_{a:X}: N::Do<0x{a:X}, 0x{op:X}>(c); if (N::Stops(c)) {{ return; }}')
                if op >> 26 in (0x2F, 0x3F) and op >> 17 & 7 in (0, 2) and s <= op & 0xFFFF < end:
                    t.append(f'    if (c.pc == 0x{op & 0xFFFF:X}) {{ goto L_{op & 0xFFFF:X}; }}')
                t.append(f'    if (c.pc != 0x{a + 1:X}) {{ goto again; }}')
            t += ['}', '']
        write(f'{out}/tgp_{part}.cpp', t + ['} // namespace mare', ''])
    t = [note + '#include "mb86233/native.h"', '', 'namespace mare {'] + [f'void TgpRun_{s:X}(Mb86233 &c);' for s in spans]
    t.append('static const uint32_t kWords[] = {' + ', '.join(f'0x{w:X}' for w in words) + '};')
    t.append('static void (*const kRun[])(Mb86233 &) = {' + ', '.join(f'TgpRun_{s:X}' for s in spans) + '};')
    t += ['extern const Mb86233Program kMb86233Program;', f'const Mb86233Program kMb86233Program{{kRun, kWords, {len(words)}}};', '} // namespace mare', '']
    write(f'{out}/tgp.cpp', t)
    print(f'{len(words)} words of the TGP\'s program')


def write(path, lines):
    text = '\n'.join(lines)
    if not os.path.exists(path) or open(path).read() != text:
        open(path, 'w').write(text)


main()
