#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
"""A kept scene (video memory in 32-bit order, registers) as a program a Dreamcast emulator runs: make_scene.py VRAM REGS
PLAYER.bin OUT.elf [OUT.ta]. The polygons are read out of the lists the capture's tile accelerator made and written again
as what a game would have sent it; OUT.ta keeps them alone (board_pixels TA=file checks them against the console).
LISTS=1: no polygons sent, the lists in video memory drawn as they are (nulldc3's refsw3)."""
import os, struct, sys
import math

vram, regs = open(sys.argv[1], 'rb').read(), open(sys.argv[2], 'rb').read()
W = lambda a: struct.unpack_from('<I', vram, a & 0x7FFFFC)[0]
reg = lambda a: struct.unpack_from('<I', regs, a)[0]
f = lambda w: struct.unpack('<f', struct.pack('<I', w))[0]

lists = [dict() for _ in range(5)]  # (address of the parameters, kind) -> [skip, triangles in the strip, tiles, shadow]
at, six, base = reg(0x2C) & 0xFFFFFC, bool(reg(0x7C) & 1 << 21), reg(0x20) & 0xF00000
for _ in range(4096):
    control = W(at)
    tile = (control >> 2 & 63, control >> 8 & 63)
    for l in range(5 if six else 4):
        p = W(at + 4 + l * 4)
        if p >> 31:
            continue
        p &= 0xFFFFFC
        for _ in range(20000):
            w = W(p)
            if w >> 29 == 7:
                if w & 1 << 28:
                    break
                p = w & 0xFFFFFC
                continue
            where, skip, shadow = base + (w & 0x1FFFFF) * 4, w >> 21 & 7, w >> 24 & 1
            def add(key, n):
                e = lists[l].setdefault(key, [skip, 0, set(), shadow])
                e[1] = max(e[1], n)
                e[2].add(tile)
            if l in (1, 3):
                for i in range((w >> 25 & 15) + 1):
                    add((where + i * 48, 'volume'), 1)
            elif not w >> 31:
                for i in range(6):
                    if w >> (30 - i) & 1:
                        add((where, 'strip'), i + 1)
            else:
                quad = w >> 29 == 5
                for i in range((w >> 25 & 15) + 1):
                    add((where + i * (12 + (4 if quad else 3) * (3 + skip) * 4), 'quad' if quad else 'strip'), 1)
            p += 4
    at += 24 if six else 20
    if control >> 31:
        break

out = bytearray()
def emit(*words):
    words = list(words) + [0] * (-len(words) % 8)
    out.extend(struct.pack('<%dI' % len(words), *words))
counts = [0] * 5
for l in (0, 1, 2, 3, 4):
    if not lists[l]:
        continue
    last = None
    for (where, kind), (skip, n, tiles, shadow) in sorted(lists[l].items()):
        counts[l] += 1
        isp, tsp, tcw = W(where), W(where + 4), W(where + 8)
        texture, offset, gouraud, uv16 = isp >> 25 & 1, isp >> 24 & 1, isp >> 23 & 1, isp >> 22 & 1
        if kind == 'volume':
            emit(4 << 29 | l << 24, isp)
            v = [W(where + 12 + i * 4) for i in range(9)]
            emit(7 << 29 | 1 << 28, *v)
            continue
        corners = 4 if kind == 'quad' else n + 2
        size = (3 + skip) * 4
        verts = []
        for i in range(corners):
            a = where + 12 + i * size
            x, y, z = W(a), W(a + 4), W(a + 8)
            a += 12
            uv = (0, 0)
            if texture:
                uv = (W(a), 0) if uv16 else (W(a), W(a + 4))
                a += 4 if uv16 else 8
            verts.append((x, y, z, uv[0], uv[1], W(a), W(a + 4) if texture and offset else 0))
        # A user clip, when the tiles it was listed in stop short of the ones it covers
        xs = [f(v[0]) for v in verts]
        ys = [f(v[1]) for v in verts]
        rect = (min(t[0] for t in tiles), min(t[1] for t in tiles), max(t[0] for t in tiles), max(t[1] for t in tiles))
        clip = 0
        if all(map(math.isfinite, xs + ys)):
            covers = (max(0, int(min(xs) // 32)), max(0, int(min(ys) // 32)), min(19, int(max(xs) // 32)), min(14, int(max(ys) // 32)))
            if covers[0] < rect[0] or covers[1] < rect[1] or covers[2] > rect[2] or covers[3] > rect[3]:
                clip = 2
        if clip and last != rect:
            emit(1 << 29, 0, 0, 0, *rect)
            last = rect
        pcw = l << 24 | 1 << 23 | 3 << 18 | clip << 16 | texture << 3 | offset << 2 | gouraud << 1 | uv16
        if kind == 'quad':
            a, b, c, d = verts
            emit(5 << 29 | pcw, isp, tsp, tcw, c[5], c[6], 0, 0)
            emit(7 << 29 | 1 << 28, *a[:3], *b[:3], *c[:3], d[0], d[1], 0, a[3], b[3], c[3])
        else:
            emit(4 << 29 | pcw, isp, tsp, tcw)
            for i, v in enumerate(verts):
                emit(7 << 29 | (1 << 28 if i == len(verts) - 1 else 0), *v)
    emit(0)
player = open(sys.argv[3], 'rb').read()
VRAM, REGS, TA = 0x8C100000, 0x8C0F0000, 0x8C900000
assert len(out) < 0x600000, 'too many polygons'
frame = reg(0x60) & 0x7FFFFC
first = reg(0x2C) & 0xFFFFFC
if all(W(first + 4 + l * 4) >> 31 for l in range(5 if six else 4)):
    first += 24 if six else 20  # (the empty entry some games start with)
objects = next(W(first + 4 + l * 4) & 0xFFFFFC for l in (0, 2, 4) if not W(first + 4 + l * 4) >> 31)
if os.environ.get('LISTS'):
    out = bytearray()
header = struct.pack('<10I', 0x4E454353, VRAM, REGS, TA, len(out), frame, (reg(0x4C) & 0x1FF) * 8, 480, objects, base)
segments = [(0x8C010000, player), (0x8C020000, header), (REGS, regs[:0x2000]), (VRAM, vram[:0x800000]), (TA, bytes(out))]
offset, heads, body = 52 + 32 * len(segments), b'', b''
for address, data in segments:
    data += bytes(-len(data) % 16)
    heads += struct.pack('<8I', 1, offset + len(body), address, address, len(data), len(data), 7, 16)
    body += data
elf = b'\x7fELF\x01\x01\x01' + bytes(9) + struct.pack('<HHIIIIIHHHHHH', 2, 42, 1, 0x8C010000, 52, offset + len(body), 0, 52, 32, len(segments), 40, 1, 0)
open(sys.argv[4], 'wb').write(elf + heads + body + bytes(40))  # (one empty section: Flycast wants a table)
if len(sys.argv) > 5:
    open(sys.argv[5], 'wb').write(bytes(out))
print(sys.argv[4], 'polygons', counts, 'sent', len(out), 'bytes')
