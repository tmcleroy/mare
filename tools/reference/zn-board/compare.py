# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""What the program did to the board on the ZN-1 core and on ours, in order: compare.py CORE/bus.txt OURS.txt (MARE_BUS_LOG=1
mare-zn-headless ... 2>&1 | grep '^bus' | cut -c5-). A register read over and over while something is waited for counts once, with the
last answer; what is compared is the register, read or written, and the value. Times are clocks of 33.8688 MHz."""
import sys


def load(path):
    out = []
    lines = [l.split() for l in open(path).read().split("\n")[:-1]] # (the last may be cut short)
    i = 0
    while i < len(lines):
        n, kind, at, value = lines[i][:4] if len(lines[i]) > 3 else lines[i][:3] + ['']
        i += 1
        if kind == '=':
            if out and out[-1][1] == 'R':
                out[-1][3] = int(value, 16)
            continue
        at, value = int(at, 16), int(value, 16) if value else 0
        if at >> 12 == 0xF802: # (the debug light: the core's log hasn't it)
            continue
        size = len(lines[i - 1][3]) // 2 if len(lines[i - 1]) > 3 else 4
        if out and kind == 'R' and out[-1][1] == 'R' and out[-1][2] == at & ~3:
            out[-1][3] = value
            out[-1][4] += 1
            continue
        shift = 0
        if kind == 'W' and not 0xF801C00 <= at < 0xF802000: # (the core has the whole word, ours the part written; the sound unit has halves)
            shift = 8 * (at & 3)
        out.append([int(n), kind, at if kind == 'W' and not shift else at & ~3, value << shift, 1, ((1 << 8 * size) - 1) << shift])
    return out


core, ours = load(sys.argv[1]), load(sys.argv[2])
n = min(len(core), len(ours))
values = 0
kinds = {}
marks = [n * k // 12 for k in range(1, 13)]
for i in range(n):
    a, b = core[i], ours[i]
    if a[1:3] != b[1:3]:
        print(f'{i} accesses in the same order, {values} of them with another value; then core and ours:')
        for j in range(max(0, i - 4), min(n, i + 5)):
            print('  ', *(f'{x[0]} {x[1]} {x[2]:07X} {x[3]:X} x{x[4]} |' for x in (core[j], ours[j])))
        break
    mask = b[5]
    if a[3] & mask != b[3] & mask:
        values += 1
        kinds[f'{a[1]} {a[2]:07X}'] = kinds.get(f'{a[1]} {a[2]:07X}', 0) + 1
        if values <= 12:
            print(f'value: access {i}, {a[1]} {a[2]:07X}: core {a[3]:X} at {a[0]} (x{a[4]}), ours {b[3]:X} at {b[0]} (x{b[4]})')
    if i in marks:
        print(f'access {i}: {a[1]} {a[2]:07X} at {a[0]} on the core, {b[0]} on ours ({(a[0] - core[0][0]) / max(1, b[0] - ours[0][0]):.3f})')
else:
    print(f'all {n} accesses in the same order, {values} with another value')
print('other values, by register:', kinds)
