# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""The core's SDRAM as it is when a game has been loaded (empty RAM, the BIOS at 4 MB, the fixed ROM at 4.5, the banked at 8), from the
player's sets, and its two keys: memory.py GAME.cfg ROMS OUT -> OUT, and the keys on standard output."""
import re, sys, zipfile
cfg, roms, out = sys.argv[1:4]
text = open(cfg).read()
value = lambda k: re.search(rf'^{k} = (.*)$', text, re.M)
sets = [value('rom_set').group(1)] + (value('rom_parent').group(1).split() if value('rom_parent') else [])
by_crc = {i.CRC: (z, i) for s in sets for z in [zipfile.ZipFile(f'{roms}/{s}.zip')] for i in z.infolist()}
memory = bytearray(32 << 20)
base = {'bios': 0x400000, 'fixed': 0x480000, 'banked': 0x800000}
keys = {}
for region, at, size, name in re.findall(r'^file = (\w+) (\w+) (\w+) (\S+)$', text, re.M):
    z, i = by_crc[int(name.split(':')[1], 16)]
    data = z.read(i)
    if region in base:
        at = base[region] + int(at, 16)
        memory[at:at + len(data)] = data
    elif region.startswith('key'):
        keys[region] = data[:8][::-1].hex()
open(out, 'wb').write(memory)
print(keys['key1'], keys['key2'])
