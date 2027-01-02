#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# accuracy.py [--check] : docs/ACCURACY.md from boards/*/accuracy.toml and every game's accuracy.toml. --check changes nothing
# and fails when a game has none, a level is unknown, something unproven names no gap, or the document is out of date.
import os
import sys
import tomllib

os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
LEVELS = {
    'same': 'Held against something independent (a console, a chip\'s own program, an FPGA core) and the same, bit for bit',
    'measured': 'Held against a real board or console, and the difference is known: the result says how much',
    'fitted': 'A figure was chosen to agree with a real board, so agreeing there proves nothing by itself',
    'documented': 'Made from the maker\'s published documents; not compared',
    'partly': 'Something was compared, but too little to speak for the whole',
    'unproven': 'Nothing independent has been held against it',
    'different': 'Known not to be as the board is: the gap says how',
}
# What a comparison was made against, the nearest to the game's own board first. Every collection that joins MARE uses these words
BASES = {
    'board': ('Real board', 'A real arcade board running a game: a recording of it, or times taken on it'),
    'fpga': ('FPGA core', 'An FPGA core of the board or its chips, simulated (or run in an FPGA)'),
    'console': ('Console, same chips', 'A real console with the same chips (PlayStation, Saturn, Dreamcast): not the arcade board itself'),
    'chip': ("Chip's own program", "The program inside the chip, run as it is"),
    'documents': ('Documents', "The maker's manuals or published timing: worked from, not compared"),
    'emulator': ('Emulator', 'An emulator (MAME, FBNeo, Flycast): never proof by itself, for it may be wrong the same way'),
    'other': ('Other', 'Something else: `against` says what'),
    'none': ('Nothing yet', 'Not compared with anything independent'),
}
ABOUT = ('picture', 'speed', 'sound', 'start') # (a shared part's: what of the game it is. The start-up is not in the summary)
KEYS = {'title', 'level', 'against', 'basis', 'result', 'gaps', 'tool'}
errors = []


def load(path):
    with open(path, 'rb') as f:
        return tomllib.load(f)


def check(where, e, keys=KEYS):
    if set(e) != keys:
        errors.append(f'{where}: has {sorted(e)}, wants {sorted(keys)}')
        return
    if e['level'] not in LEVELS:
        errors.append(f'{where}: no such level: {e["level"]}')
    if e['basis'] not in BASES:
        errors.append(f'{where}: no such basis: {e["basis"]}')
    if (e['basis'] == 'none') != (e['level'] == 'unproven') and e['level'] != 'different':
        errors.append(f'{where}: {e["level"]}, but its basis is {e["basis"]}')
    if (e['basis'] == 'documents') != (e['level'] == 'documented'):
        errors.append(f'{where}: {e["level"]}, but its basis is {e["basis"]}')
    if e['level'] not in ('same', 'measured') and not e['gaps']:
        errors.append(f'{where}: {e["level"]}, but names no gap')
    if e['level'] in ('same', 'measured', 'fitted') and not e['tool']:
        errors.append(f'{where}: {e["level"]}, but names no tool that shows it')


def cell(s):
    return s.replace('|', '\\|')


shared = {}
for source in ('boards/zn/accuracy.toml', 'boards/stv/accuracy.toml', 'boards/model2/accuracy.toml', 'boards/kaneko/accuracy.toml', 'naomi/accuracy.toml'):
    for name, e in load(source)['part'].items():
        check(f'{source}, {name}', e, KEYS | {'about'})
        if e.get('about') not in ABOUT:
            errors.append(f'{source}, {name}: about must be one of {ABOUT}')
        shared[name] = e
games = []
for folder, g in [(f, g) for f in ('games', 'naomi/games') for g in sorted(os.listdir(f))]:
    if not os.path.exists(f'{folder}/{g}/game.cfg'):
        continue
    path = f'{folder}/{g}/accuracy.toml'
    if not os.path.exists(path):
        errors.append(f'{path}: missing (every game says what it was compared with and what is not known)')
        continue
    info, a = load(f'{folder}/{g}/game.toml'), load(path)
    for e in a['compared']:
        check(f'{path}, {e.get("title")}', e)
    for need in ('Picture', 'Speed'):
        if need not in [e['title'] for e in a['compared']]:
            errors.append(f'{path}: says nothing of {need.lower()}')
    for p in a['parts']:
        if p not in shared:
            errors.append(f'{path}: no such part: {p}')
    games.append((info['title'], g, info['board'], a))
if errors:
    sys.exit('\n'.join(errors))


# What the picture, the speed or the sound was held against: (is it the game itself that was, or only parts it shares with others;
# against what, nearest to the board first; is there a part of it nothing was held against)
def summary(a, about):
    own = [e['basis'] for e in a['compared'] if {'Picture': 'picture', 'Speed': 'speed'}.get(e['title'], 'sound') == about]
    parts = [shared[p]['basis'] for p in a['parts'] if shared[p]['about'] == about]
    itself = any(b != 'none' for b in own)
    every = own if itself and about != 'sound' else (own if itself else []) + parts
    return itself, [b for b in BASES if b in every and b != 'none'], 'none' in every or not every


def told(a, about):
    itself, against, missing = summary(a, about)
    if not against:
        return BASES['none'][0]
    return ' + '.join(BASES[b][0] for b in against) + ('' if itself else '\\*') + (' (not all)' if missing else '')


games.sort(key=lambda g: g[0].lower())
used = {p for _, _, _, a in games for p in a['parts']}
if set(shared) - used:
    sys.exit(f'boards/*/accuracy.toml: no game has {sorted(set(shared) - used)}')

out = ['# How near each game is to its board', '',
       '<!-- Made by tools/accuracy.py from boards/*/accuracy.toml, naomi/accuracy.toml and every game\'s accuracy.toml: change those, not this. -->', '',
       'What was compared, with what, how it came out, and what is known to be missing. How the comparisons were made is in [ZN.md](ZN.md),',
       '[ST-V-TIMING.md](ST-V-TIMING.md) and [the NAOMI\'s](../naomi/docs/ACCURACY.md). MAME is never the judge.', '',
       '**Measured against** says what a game was held against, the nearest to its own board first:', '',
       '| Measured against | Means |', '|---|---|']
out += [f'| **{name}** (`{k}`) | {what} |' for k, (name, what) in BASES.items()]
out += ['', '- **\\*** : the game itself was not compared; the chips it shares with other games were.',
       '- **(not all)**: a part of it has been held against nothing.', '',
       'How it came out is the level:', '',
       '| Word | Means |', '|---|---|']
out += [f'| **{k}** | {v} |' for k, v in LEVELS.items()]
out += ['', '## At a glance', '', 'What each game was measured against; how it came out is under each game.', '',
        '| Game | Board | Picture | Speed | Sound | Gaps written down |', '|---|---|---|---|---|---|']


def every_gap(a):
    return a['gaps'] + [x for e in a['compared'] for x in e['gaps']] + [x for p in a['parts'] for x in shared[p]['gaps']]


for title, g, board, a in games:
    anchor = ''.join(c for c in title.lower().replace(' ', '-') if c.isalnum() or c == '-')
    out.append(f'| [{title}](#{anchor}) | {board} | {told(a, "picture")} | {told(a, "speed")} | {told(a, "sound")} | {len(every_gap(a))} |')
out += ['', '## Parts shared by several games', '', '| Part | Games | Level | Held against | Result | Tool |', '|---|---|---|---|---|---|']
for p, e in shared.items():
    n = sum(p in a['parts'] for _, _, _, a in games)
    out.append(f'| {e["title"]} (`{p}`) | {n} | **{e["level"]}** | {cell(e["against"])} | {cell(e["result"])} | {e["tool"]} |')
out += ['', 'Their gaps:', '']
for p, e in shared.items():
    out += [f'- `{p}`: {x}.' for x in e['gaps']]
out += ['', '## Game by game']
for title, g, board, a in games:
    out += ['', f'### {title}', '', '| | Level | Held against | Result | Tool |', '|---|---|---|---|---|']
    out += [f'| {e["title"]} | **{e["level"]}** | {cell(e["against"])} | {cell(e["result"])} | {e["tool"]} |' for e in a['compared']]
    if a['parts']:
        out += ['', 'Shared: ' + ', '.join(f'`{p}` ({shared[p]["level"]})' for p in a['parts']) + '.']
    own = [x for e in a['compared'] for x in e['gaps']] + a['gaps']
    if own:
        out += ['', 'Known gaps of its own:', ''] + [f'- {x}.' for x in own]
text = '\n'.join(out) + '\n'
# (for the launcher: a game's id, then for the picture, the speed and the sound what `summary` says)
table = ['// SPDX-License-Identifier: GPL-3.0-only', '// Copyright (C) 2026 Tommy McLeroy. Part of MARE.', '//',
         '// Made by tools/accuracy.py from every game\'s accuracy.toml: change those, not this.',
         '// {id, {is it the game itself that was compared, against what (nearest to the board first), is a part of it compared with nothing} x 3}']
for _, g, _, a in sorted(games, key=lambda g: g[1]):
    cells = [f'{{{str(i).lower()}, "{" ".join(b)}", {str(m).lower()}}}' for i, b, m in (summary(a, about) for about in ('picture', 'speed', 'sound'))]
    table.append(f'{{"{g}", {", ".join(cells)}}},')
made = {'docs/ACCURACY.md': text, 'launcher/src/game_accuracy.inc': '\n'.join(table) + '\n'}
if '--check' in sys.argv:
    for path, want in made.items():
        if not os.path.exists(path) or open(path).read() != want:
            sys.exit(f'{path} is out of date: run tools/accuracy.py')
    print(f'ok: {len(games)} games say how near they are to their boards')
else:
    for path, want in made.items():
        with open(path, 'w') as f:
            f.write(want)
    print(f'docs/ACCURACY.md: {len(games)} games')
