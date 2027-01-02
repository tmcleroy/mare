#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# games.py ROMS [ID...] : the list tools/requirements/measure.ps1 goes by, for MARE's games. ROMS: the folder with zn, stv, model2 and naomi in it, as
# Windows calls it (E:\\MARE-roms). The play is made up: coins, start, and the stick and buttons at random, the same for the same game.
import glob
import os
import random
import sys

os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), '../..'))
roms, only = sys.argv[1], sys.argv[2:]
for path in sorted(glob.glob('games/*/game.cfg')) + sorted(glob.glob('naomi/games/*/game.cfg')):
    game = os.path.basename(os.path.dirname(path))
    if only and game not in only:
        continue
    cfg = {}
    for line in open(path, encoding='utf-8'):
        if '=' in line and not line.startswith('#'):
            key, value = line.split('=', 1)
            cfg.setdefault(key.strip(), value.strip())
    naomi = path.startswith('naomi')
    rnd = random.Random(game)
    coin = 3600 if naomi else int(cfg.get('check_coin', 900))
    first, play = coin + 900, []
    last = first + 3000
    for f in range(coin, last, 600):
        if naomi: # (its one coin of the option, then the coin's own bit is not a player's: start, again and again)
            play.append(f'--press {f + 70}:5:8000')
        else:
            play += [f'--system {f}:5:0x4', f'--system {f + 30}:5:0x4', f'--system {f + 70}:5:0x10']
    if naomi:
        play.insert(0, f'--unpaced --coin-at {coin}') # (the other program is unpaced by --frames alone)
    f = coin + 120
    while f < last:
        n = rnd.randint(12, 60) # (long enough apart for a command line to hold them all)
        if naomi: # (JVS: the stick 0x3C00, buttons 1 to 6 from 0x0200 down, but for 0x0001 to 0x0008)
            bits = rnd.choice((0, 0x2000, 0x1000, 0x800, 0x400)) | rnd.choice((0, 0x200, 0x100, 0x80, 0x40))
            play.append(f'--press {f}:{n}:{bits:x}')
        else:
            play.append(f'--press {f}:{n}:{rnd.choice((0, 1, 2, 4, 8)) + 16 * rnd.randint(0, 7)}')
        f += n
    folder = 'naomi' if naomi else 'stv' if cfg.get('board') == 'stv' else 'model2' if cfg.get('board', '').startswith('model2') else 'kaneko' if cfg.get('board') == 'kaneko' else 'zn'
    name = cfg['rom_set']
    print('|'.join((game, f'{roms}\\{folder}\\{name}', '60', str(first), ' '.join(play))))
