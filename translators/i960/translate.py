#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""An i960 program as C++, an instruction at a time (cpus/i960/native.h says how).

  translate.py FOUND... OUT_FOLDER     FOUND: files of mare-model2-explore's, any number of runs: an instruction a line, its address
                                       and its words. A piece for each 4 KB, eight or so of them a file."""
import os
import sys

FILES = 12


def main():
    *files, out = sys.argv[1:]
    code = {}
    for f in files:
        for l in open(f):
            at, op, extra = (int(x, 16) for x in l.split())
            assert code.setdefault(at, (op, extra)) == (op, extra), f'{at:X} is not the same in every run'
    os.makedirs(out, exist_ok=True)
    pieces = {}
    for at in sorted(code):
        pieces.setdefault(at >> 12, []).append(at)
    texts, names = [], []
    for n, order in pieces.items():
        here = set(order)
        t = [f'static const uint32_t kWords_{n:X}[] = {{' + ', '.join(f'0x{a:X}, 0x{code[a][0]:X}, 0x{code[a][1]:X}' for a in order) + '};',
             f'static void Run_{n:X}(I960 &c) {{', 'again:', '    switch (c.ip) {']
        t += [f'    case 0x{a:X}: goto L_{a:X};' for a in order] + ['    default: return;', '    }']
        for i, a in enumerate(order):
            op, extra = code[a]
            kind, two = op >> 24, kind_has_extra(op)
            after = a + (8 if two else 4)
            t.append(f'L_{a:X}: N::Do<0x{a:X}, 0x{op:X}{f", 0x{extra:X}" if two else ""}>(c); if (c.Stops()) {{ return; }}')
            to = None
            if kind in (0x08, 0x09, 0x0B) or 0x10 <= kind < 0x18:
                to = a + (((op & 0xFFFFFF) ^ 0x800000) - 0x800000) & ~3
            elif 0x30 <= kind < 0x40:
                to = a + (((op & 0x1FFF) ^ 0x1000) - 0x1000) & ~3
            straight = not (kind < 0x20 or 0x30 <= kind < 0x40 or 0x84 <= kind <= 0x86 or kind in (0x60, 0x65, 0x66))  # (synmovq to the processor itself, modpc and calls lead elsewhere)
            if to in here:
                t.append(f'    if (c.ip == 0x{to:X}) {{ goto L_{to:X}; }}')
            follows = i + 1 < len(order) and order[i + 1] == after
            if straight and after in here:
                if not follows:
                    t.append(f'    goto L_{after:X};')
            elif after in here and kind not in (0x08, 0x09, 0x0A, 0x0B, 0x84, 0x85, 0x86):
                t.append(f'    if (c.ip == 0x{after:X}) {{ goto L_{after:X}; }}\n    goto again;')
            else:
                t.append('    goto again;')
        t += ['}', '']
        texts.append((len(order), '\n'.join(t)))
        names.append((n, order))
    # (files of about the same size)
    groups = [[0, []] for _ in range(FILES)]
    for size, text, name in sorted(((s, t, n) for (s, t), n in zip(texts, names)), key=lambda x: -x[0]):
        g = min(groups, key=lambda g: g[0])
        g[0] += size
        g[1].append((text, name))
    note = '// Made by translators/i960/translate.py from the game\'s program. Not for the repository.\n'
    for i, (_, parts) in enumerate(groups):
        text = note + '#include "i960/native_code.h"\n\nnamespace mare {\nusing N = I960Code;\n\n' + '\n'.join(t for t, _ in parts)
        text += f'\nextern const I960Piece kI960Pieces{i}[];\nconst I960Piece kI960Pieces{i}[] = {{\n'
        text += ''.join(f'    {{0x{o[0]:X}, 0x{o[-1]:X}, Run_{n:X}, kWords_{n:X}, {len(o)}}},\n' for _, (n, o) in parts) + '    {0, 0, nullptr, nullptr, 0}};\n} // namespace mare\n'
        write(f'{out}/i960_{i:02}.cpp', text)
    text = note + '#include "i960/native.h"\n\n#include <initializer_list>\n\nnamespace mare {\n' + ''.join(f'extern const I960Piece kI960Pieces{i}[];\n' for i in range(FILES))
    count = sum(len(p) for _, p in groups)
    text += f'static const struct All {{\n    I960Piece pieces[{count}];\n    All() {{\n        uint32_t n = 0;\n        for (const I960Piece *p : {{' + ', '.join(f'kI960Pieces{i}' for i in range(FILES))
    text += '}) {\n            for (; p->run; p++) {\n                pieces[n++] = *p;\n            }\n        }\n    }\n} kAll;\n'
    text += f'extern const I960Program kI960Program;\nconst I960Program kI960Program{{kAll.pieces, {count}}};\n}} // namespace mare\n'
    write(f'{out}/i960.cpp', text)
    print(f'{len(code)} instructions of the i960, in {count} pieces')


def kind_has_extra(op):
    mode = op >> 10 & 15
    return op >> 24 >= 0x80 and op & 0x1000 and (mode == 5 or mode >= 12)


def write(path, text):
    if not os.path.exists(path) or open(path).read() != text:
        open(path, 'w').write(text)


main()
