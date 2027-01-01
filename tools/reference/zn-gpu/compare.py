#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""compare.py IN.vram CORE.vram OURS.vram [PICTURE.png]: how many of the pixels drawn differ, and by how much."""
import struct, subprocess, sys
a, b, c = (struct.unpack('<%dH' % (len(d) // 2), d) for d in (open(f, 'rb').read() for f in sys.argv[1:4]))
N = len(b)
drawn = sum(1 for i in range(N) if a[i] != b[i] or a[i] != c[i])
diff = [i for i in range(N) if b[i] != c[i]]
def far(x, y): return max(abs((x >> s & 31) - (y >> s & 31)) for s in (0, 5, 10))
big = [i for i in diff if far(b[i], c[i]) > 1]
missed = sum(1 for i in diff if c[i] == a[i]); extra = sum(1 for i in diff if b[i] == a[i])
print(f'changed {drawn}, differ {len(diff)} ({100 * len(diff) / max(drawn, 1):.3f} %), by more than one step {len(big)}, only the mask bit {sum(1 for i in diff if (b[i] ^ c[i]) == 0x8000)}, only the core drew {missed}, only we drew {extra}')
for i in big[:5]: print(f'  x {i % 1024} y {i // 1024}: before {a[i]:04x} core {b[i]:04x} ours {c[i]:04x}')
if len(sys.argv) > 4:
    def rgb(v): return bytes(((v & 31) << 3, (v >> 5 & 31) << 3, (v >> 10 & 31) << 3))
    d = set(diff)
    data = b''.join(b'\xff\0\xff' if i in d else rgb(b[i]) for i in range(N))
    subprocess.run(['magick', '-size', '1024x%d' % (N // 1024), '-depth', '8', 'rgb:-', sys.argv[4]], input=data, check=True)
