#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
"""loops.c's results beside a console's: loops.py NAME=FILE... (each file has ten "L <hex>" lines, cycles a turn x 100)."""
import sys
# (skmp's shrike4-rtl, rtl/v1/spec: caches-sq.md 6.1 and bsc-memmap.md 6.4, CPU cycles on a Dreamcast)
CONSOLE = [('load, in the cache', 3.17), ('load, a new line each time', 18.42), ('load, a new memory row each time', 28.10),
           ('load, uncached', 18.40), ('store, a new line each time over written ones', 41.60), ('store, uncached', 10.12),
           ('a system bus register read', 18.00), ('a PowerVR2 register read', 76.00), ('texture memory read', 97.75),
           ('texture memory written', 23.75)]
runs = [(a.split('=', 1)[0], [int(l.split()[1], 16) / 100 for l in open(a.split('=', 1)[1], errors='replace') if l.startswith('L ')][:10]) for a in sys.argv[1:]]
print('%-46s %8s' % ('CPU cycles a turn', 'console') + ''.join('%12s' % n for n, _ in runs))
for i, (name, c) in enumerate(CONSOLE):
    print('%-46s %8.2f' % (name, c) + ''.join('%12.2f' % r[i] for _, r in runs))
