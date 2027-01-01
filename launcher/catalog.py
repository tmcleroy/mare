#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# What the launcher knows of every game, from its catalog entry (<games>/<id>/game.toml), as a C++ table, and the fonts as
# bytes: catalog.py OUT.inc FONTS_OUT.inc INTER_FOLDER VOCAB WORK_DIR GAMES_FOLDER...
# A game is said to be native when its code has been translated (WORK_DIR/<id>/native) and its game.cfg has no `interpreted = `, the share of
# its main processor's work still interpreted, in per cent (tools/playthrough.sh check): the line goes once it is near 0; naomi/'s when
# tools/translate_all.sh made its program with its code and its sound driver translated (naomi/build/programs/<id>.native).
import json, pathlib, sys, tomllib
out, fonts_out, fonts, vocab_file, work, *folders = map(pathlib.Path, sys.argv[1:])
vocab = tomllib.loads(vocab_file.read_text())
s = lambda t: json.dumps(t, ensure_ascii=False)
rows, seen = [], set()
interpreted = lambda cfg: cfg.exists() and any(line.split('=')[0].strip() == 'interpreted' for line in cfg.read_text().splitlines())
for folder in folders:
    for path in sorted(folder.glob('*/game.toml')):
        g = tomllib.loads(path.read_text())
        assert g['id'] not in seen, f'{path}: two games are called {g["id"]}'
        seen.add(g['id'])
        board = vocab['board'][g['board']]
        fam = 'sony-zn' if board['family'] in ('sony-zn', 'namco') else board['family']
        sys_name = 'ZN family' if fam == 'sony-zn' else (vocab['family'].get(fam) or board['label'])
        p = g.get('players', {})
        rows.append('{' + ', '.join([s(g['id']), s(g['title']), s(fam), s(sys_name),
            s(g['board']), s(board['label']), s(g['genre']), s(vocab['genre'][g['genre']]), s('|'.join(g['developer'])), s('|'.join(g.get('series', []))),
            s('|'.join(vocab['feature'][f] for f in g.get('features', []))), s(str(g['released'])[:4]),
            s(g.get('orientation', 'horizontal')), str(p.get('max', 1)), str(g.get('controls', {}).get('buttons', 0)),
            str(bool(p.get('coop'))).lower(), str(bool(p.get('versus'))).lower(),
            str((folder.parent / 'build/programs' / f"{g['id']}.native").exists() if folder.parts[0] == 'naomi' else any((work / g['id'] / 'native').glob('*.cpp')) and not interpreted(folder.parent / 'games' / g['id'] / 'game.cfg')).lower()]) + '},')
def write(path, text):  # (left alone when it is the same: nothing is compiled again)
    if not path.exists() or path.read_text() != text:
        path.write_text(text)
write(out, '\n'.join(rows) + '\n')
write(fonts_out, ''.join(
    f'static const unsigned char kInter{name}[] = {{{",".join(map(str, (fonts / f"Inter-{name}.ttf").read_bytes()))}}};\n'
    for name in ('Medium', 'Bold', 'BlackItalic')))  # (Regular: recomp-common's launcher has it)
