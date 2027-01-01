#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""Which options each game's program offers: feature_matrix.py FOLDER_OF_PROGRAMS OUT.csv
One row an option, one column a game (x: offered). On the screen: the options some games of a genre have and others lack."""
import csv, pathlib, subprocess, sys, tomllib
programs, out = map(pathlib.Path, sys.argv[1:3])
top = pathlib.Path(__file__).resolve().parent.parent
games, options = {}, {}
for toml in sorted([*top.glob('games/*/game.toml'), *top.glob('naomi/games/*/game.toml')]):
    id, family = toml.parent.name, 'naomi' if 'naomi' in toml.parts[len(top.parts):] else 'mare'
    if not (programs / id).exists():
        print(f'no program: {id}')
        continue
    lines = subprocess.run([programs / id, '--list-features'], capture_output=True, text=True, timeout=60).stdout.splitlines()
    rows = [line.split('\t') for line in lines if line.count('\t') >= 3]
    games[id] = (family, tomllib.loads(toml.read_text())['genre'], {r[0] for r in rows})
    for r in rows:
        options.setdefault(r[0], (r[1], r[3]))
with out.open('w', newline='') as f:
    w = csv.writer(f, lineterminator='\n')
    w.writerow(['option', 'page', 'name', *games])
    w.writerow(['', '', 'family / genre', *[f'{g[0]} / {g[1]}' for g in games.values()]])
    for id, (page, name) in sorted(options.items(), key=lambda o: (o[1][0], o[0])):
        w.writerow([id, page, name, *['x' if id in g[2] else '' for g in games.values()]])
print(f'{len(games)} games, {len(options)} options: {out}')
for genre in sorted({g[1] for g in games.values()}):
    these = {i: g for i, g in games.items() if g[1] == genre}
    for id, (page, name) in sorted(options.items(), key=lambda o: o[1]):
        have = [i for i, g in these.items() if id in g[2]]
        if len(these) > 2 and len(these) / 2 <= len(have) < len(these):
            print(f'{genre}: {page} > {name} ({id}): not in {" ".join(i for i in these if i not in have)}')
