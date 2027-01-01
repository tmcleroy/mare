# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# random_log.py SEED SAMPLES PREFIX [voice|sweep|pitch|noise|reverb|irq]... : a log of random use (all of it unless named)
import random, struct, sys
seed, count, prefix = int(sys.argv[1]), int(sys.argv[2]), sys.argv[3]
# Left out, as the core has them wrong: exponential rises slower than shift 9 (it hurries above 0x6000 where the console slows),
# sweeps up from below 0 (it stops them at 0), and sweeps of unlike rates (the first wait of a sweep is worked out from the volume looked at before it: so all end alike here)
use = set(sys.argv[4:]) or {'sweep', 'pitch', 'noise', 'reverb', 'irq'}
r = random.Random(seed)
ram = bytearray(0x80000)
for at in range(0x1000, 0x70000, 16): # blocks: some loop starts, some ends with and without a repeat
    flags = r.choice([0] * 12 + [4, 4, 1, 3, 3, 7])
    ram[at:at + 16] = bytes([r.randrange(5) << 4 | r.randrange(4, 14), flags]) + r.randbytes(14)
out = []
rate = r.randrange(9) << 2 | r.randrange(4) if seed % 2 else r.randrange(9, 18) << 2 | r.randrange(4)
w = lambda at, v: out.append(f'1 {at} {v & 0xFFFF}')
def volume():
    if 'sweep' in use and r.random() < .3: return 0x8000 | r.choice([0, 1, 3] if rate > 39 else [0, 1, 2, 3]) << 13 | rate
    return r.randrange(0x4000 if 'sweep' in use else 0x8000) & ~0x7F | rate
def setup(v):
    b = v * 16
    w(b, volume()); w(b + 2, volume())
    w(b + 4, r.choice([r.randrange(0x400, 0x1800), 0x1000, r.randrange(0x3F00)]))
    w(b + 6, r.randrange(0x200, 0xE000) & ~1)
    rise = r.randrange(2); w(b + 8, rise << 15 | r.randrange(10 if rise else 16) << 10 | r.randrange(4) << 8 | r.randrange(256))
    way = r.randrange(4); w(b + 10, way << 14 | r.randrange(10 if way == 2 else 20) << 8 | r.randrange(4) << 6 | r.randrange(2) << 5 | r.randrange(18))
    if r.random() < .1: w(b + 14, r.randrange(0x200, 0xE000) & ~1)
control = 0xC000 | (r.randrange(12) << 10 if 'noise' in use else 0) | (0x80 if 'reverb' in use else 0) | (0x40 if 'irq' in use else 0)
w(0x180, 0x3F80 | rate); w(0x182, 0x3000 | rate); out.append('0 0 0') # (so that the first sweep finds this rate too)
if 'reverb' in use:
    w(0x184, 0x4000); w(0x186, 0x5000); w(0x1A2, r.choice([0xE000, 0xE800, 0xF000, 0xE128]))
    for i in range(32):
        at = 0x1C0 + i * 2
        v = r.randrange(0x40, 0xF00) if i in (0, 1) or 10 <= i < 30 else r.randrange(-0x7000, 0x7000)
        w(at, v)
    w(0x1FC, 0x5000); w(0x1FE, 0x6000)
if 'irq' in use: w(0x1A4, r.choice([r.randrange(0x200, 0x4000), 0x10, 0x150, 0x1A0]))
w(0x1AA, control)
for v in range(24): setup(v)
mask = lambda: r.getrandbits(24) & r.getrandbits(24)
def flags():
    for at, on in ((0x190, 'pitch'), (0x194, 'noise'), (0x198, 'reverb')):
        if on in use:
            m = mask(); w(at, m); w(at + 2, m >> 16)
flags(); w(0x188, 0xFFFF); w(0x18A, 0xFF)
for s in range(count):
    out.append('0 0 0')
    if r.random() < .02: setup(r.randrange(24))
    if r.random() < .02: m = mask(); w(0x188, m); w(0x18A, m >> 16)
    if r.random() < .02: m = mask(); w(0x18C, m); w(0x18E, m >> 16)
    if r.random() < .003: flags()
    if 'irq' in use and r.random() < .01: w(0x1AA, control & ~0x40); w(0x1A4, r.randrange(0x200, 0xE000)); w(0x1AA, control)
    if r.random() < .02: out.append(f'2 {r.randrange(0x1000, 0x70000) & ~1 | 2} {r.randrange(0x10000)}')
open(prefix + '.txt', 'w').write('\n'.join(out) + '\n'); open(prefix + '.ram', 'wb').write(ram)
