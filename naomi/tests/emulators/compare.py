#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
"""A frame buffer the player sent (or a .raw of 640 x 480 x 16 bits) against a console's: compare.py RESULT CONSOLE.(bmp|vram)
[REGS] [OUT.png-less BMP]. Says how many pixels are the same and how far the others are. The bottom line is left out, as
in board_pixels: the chip's own fault is there."""
import struct, sys

def result(path):
    d = open(path, 'rb').read()
    if path.endswith('.raw'):
        return None, struct.unpack('<%dH' % (640 * 480), d[:614400])
    # (the first run that came out whole: some start the program twice)
    for run in d.decode('latin1').split('TIME ')[1:]:
        time, _, rest = run.partition('\n')
        rows = rest.split('FRAME\n')[-1].split('END')[0].split()
        if len(rows) == 480 and all(len(r) == 2560 for r in rows):
            time = int(time, 16) * 80e-6
            break
    else:
        sys.exit(path + ': no whole frame')
    px = []
    for r in rows:
        for i in range(0, 2560, 8):
            w = int(r[i:i + 8], 16)
            px += [w & 0xFFFF, w >> 16]
    return time, px

def console(path, regs):
    d = open(path, 'rb').read()
    if path.endswith('.bmp'):
        o, = struct.unpack_from('<I', d, 10)
        w, h = struct.unpack_from('<ii', d, 18)
        n, pitch = d[28] // 8, (w * (d[28] // 8) + 3) & ~3
        H = abs(h)
        return w, H, lambda x, y: tuple(d[o + (H - 1 - y if h > 0 else y) * pitch + x * n:][:3][::-1])
    r = open(regs, 'rb').read()
    sof, stride = struct.unpack_from('<I', r, 0x60)[0] & 0x7FFFFC, (struct.unpack_from('<I', r, 0x4C)[0] & 0x1FF) * 8
    return 640, 480, lambda x, y: wide(struct.unpack_from('<H', d, (sof + y * stride + x * 2) & 0x7FFFFF)[0])

wide = lambda v: ((v >> 11) << 3 | v >> 13, (v >> 5 & 63) << 2 | (v >> 9 & 3), (v & 31) << 3 | (v >> 2 & 7))
if __name__ == '__main__':
    time, px = result(sys.argv[1])
    w, h, c = console(sys.argv[2], sys.argv[3] if len(sys.argv) > 3 else None)
    same = near = total = err = 0
    for y in range(min(h, 479)):
        for x in range(w):
            a, b = wide(px[y * 640 + x]), c(x, y)
            d = [abs(i - j) for i, j in zip(a, b)]
            total += 1
            same += a == b
            near += max(d) <= 8
            err += sum(d)
    print('%.2f%% the console\'s exactly (%d not), %.2f%% within 8, %.3f a channel on average%s' % (
        100 * same / total, total - same, 100 * near / total, err / total / 3, '' if time is None else ', %.2f ms' % time))
    if len(sys.argv) > 4:
        body = b''.join(bytes(v for x in range(640) for v in wide(px[y * 640 + x])[::-1]) for y in range(479, -1, -1))
        open(sys.argv[4], 'wb').write(b'BM' + struct.pack('<IHHIIiiHHIIiiII', 54 + len(body), 0, 0, 54, 40, 640, 480, 1, 24, 0, len(body), 0, 0, 0, 0) + body)
