#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""random_log.py SEED COUNT OUT: OUT.txt and OUT.vram, every kind of drawing with random shapes, colours and settings.
Textures and their colours are read from the right half, drawing is in the left, so nothing reads what it is drawing."""
import random, sys
r = random.Random(int(sys.argv[1])); n = int(sys.argv[2]); out = open(sys.argv[3] + '.txt', 'w')
open(sys.argv[3] + '.vram', 'wb').write(b''.join((0 if r.random() < .1 else r.getrandbits(16)).to_bytes(2, 'little') for _ in range(1 << 19)) + bytes(1 << 20))
def w(v, port=0): out.write(f'{port} {v & 0xffffffff:08X}\n')
col = lambda: r.getrandbits(24)
def page(): return r.randrange(8, 12) | r.getrandbits(1) << 4 | r.getrandbits(2) << 5 | r.randrange(3) << 7
def clut(): return (48 | r.randrange(512) << 6) << 16 # (256 colours end at the right edge)
uv = lambda: r.getrandbits(16)
w(0x08000001, 1); w(0xE3000000); w(0xE4000000 | 511 | 511 << 10); w(0xE5000000)
for _ in range(n):
    k = r.random(); cx, cy, s = r.randrange(-40, 550), r.randrange(-40, 550), r.choice((4, 20, 60, 160))
    xy = lambda: ((cx + r.randrange(-s, s + 1)) & 2047) | ((cy + r.randrange(-s, s + 1)) & 2047) << 16
    if k < .25:
        q = r.randrange(6)
        if q == 0: w(0xE1000000 | page() | r.getrandbits(1) << 9 | 1 << 10)
        elif q == 1: w(0xE2000000 | (r.getrandbits(20) if r.random() < .5 else 0))
        elif q == 2:
            x, y = r.randrange(0, 200), r.randrange(0, 200); w(0xE3000000 | x | y << 10); w(0xE4000000 | r.randrange(x + 50, 512) | r.randrange(y + 50, 512) << 10)
        elif q == 3: w(0xE5000000 | (r.randrange(-60, 60) & 2047) | (r.randrange(-60, 60) & 2047) << 11)
        elif q == 4: w(0xE6000000 | (r.getrandbits(2) if r.random() < .4 else 0))
        else: w(0x02000000 | col()); w(r.randrange(400) | r.randrange(400) << 16); w(r.randrange(1, 90) | r.randrange(1, 60) << 16)
    elif k < .7:
        o = 0x20 | r.getrandbits(5); m = 4 if o & 8 else 3; w(o << 24 | col())
        for i in range(m):
            if i and o & 16: w(col())
            w(xy())
            if o & 4: w(uv() | (clut() if i == 0 else page() << 16 if i == 1 else 0))
    elif k < .85:
        o = 0x60 | r.getrandbits(5); w(o << 24 | col()); w(xy())
        if o & 4: w(uv() | clut())
        if not o & 0x18: w(r.randrange(1, 100) | r.randrange(1, 60) << 16)
    elif k < .95:
        o = 0x40 | r.getrandbits(1) << 4 | r.getrandbits(1) << 3 | r.getrandbits(1) << 1; w(o << 24 | col()); w(xy())
        for i in range(r.randrange(1, 5) if o & 8 else 1):
            if o & 16: w(col())
            w(xy())
        if o & 8: w(0x55555555)
    elif k < .98:
        w(0xE6000000) # (the core doesn't test the mask of what an upload or a copy lands on: "todo" in its source)
        W, H = r.randrange(1, 40), r.randrange(1, 20); w(0xA0000000); w(r.randrange(470) | r.randrange(490) << 16); w(W | H << 16)
        for i in range((W * H + 1) // 2): w(r.getrandbits(32))
    else: w(0xE6000000); w(0x80000000); w(r.randrange(512, 900) | r.randrange(400) << 16); w(r.randrange(400) | r.randrange(400) << 16); w(r.randrange(1, 90) | r.randrange(1, 60) << 16)
