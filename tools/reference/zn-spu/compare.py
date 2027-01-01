# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# compare.py CORE OURS NAME : how many samples differ, where first, by how much
import sys
a, b = ([[int(x) for x in l.split()] for l in open(f)] for f in sys.argv[1:3])
n = min(len(a), len(b)); d = [i for i in range(n) if a[i][:2] != b[i][:2]]
heard = sum(1 for x in a if x[0] or x[1]); most = max((abs(a[i][s] - b[i][s]) for i in d for s in (0, 1)), default=0)
loud = max((abs(x[s]) for x in a for s in (0, 1)), default=0)
irq = sum(1 for i in range(n) if a[i][2] != b[i][2]); asked = sum(x[2] for x in a)
print(f"   {sys.argv[3]}: {n} samples ({heard} not silent, loudest {loud}), {len(d)} differ" + (f", first {d[0]}, by at most {most}" if d else "") + f"; interrupts {asked}, {irq} differ")
