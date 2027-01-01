#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""Virtua Fighter 2: does the board's time cost the game steps, and what does counting it cost this computer (docs/MODEL2.md, "No slowdown to take off").
Four builds of vf2-headless: as it is, and with these put into cpus/i960 for the measuring (not kept there), one, the other and both:
  flat   every instruction one cycle, nothing else counted: in One (one.h) `this->cycles++` and locals named cycles, m_last and m_began that
         take what it counts; Fetched, Loads (after its test of `stalled`), Stores and MoveSet return at once
  skip   the game's wait for the blank passed over: in I960Code::Do (native_code.h), at 00010F98 and while the byte at 00500000 is 0,
         c.cycles = std::max(c.cycles, c.m_until)
Each: --frame-log FILE --hash-log HASHES --watch 500018:4 --watch 50002A:1 --watch 500030:1 --watch 500028:2, the same play.
  slowdown.py steps FILE HASHES     by screen and part: frames, those whose work was not done at the blank, and pictures shown twice
  slowdown.py time FILE...          the same run several times (its quickest at each frame): median, 95 and 99 in a hundred, in fights and all"""
import sys
from collections import Counter

WAITS = {'00010f98', '00010fa0'}  # (where it waits for the blank)
rows = [[line.split() for line in open(f)] for f in sys.argv[2:]]
if sys.argv[1] == 'steps':
    log, hashes = rows
    frames, late, twice = Counter(), Counter(), Counter()
    for i in range(1, len(log)):
        part = (log[i][6], log[i][7])
        frames[part] += 1
        late[part] += log[i][2] not in WAITS
        twice[part] += hashes[i][6] == hashes[i - 1][6]
    for part, n in frames.most_common():
        print(f'screen {part[0]} part {part[1]}: {n} frames, {late[part]} not done in time, {twice[part]} pictures again')
else:
    best = [(min(float(x[1]) for x in at), at[0][6] == '9' and at[0][7] == '9') for at in zip(*rows)]
    for name, times in (('fights', sorted(t for t, fight in best if fight)), ('all', sorted(t for t, _ in best))):
        if times:
            print(name, len(times), 'frames: ' + ', '.join(f'{times[int(len(times) * p)]:.2f} ms at {p:.0%}' for p in (0.5, 0.95, 0.99)))
