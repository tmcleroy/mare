#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
# Recordings made by older programs still open and play the same (port/replay_head.h): those of tests/old_recordings.txt that are in
# FOLDER, known by their checksums, played to the end and sought in, every hash in them compared; then each written as the state
# version before had it, and played again. No window. Those of the list that aren't there are named: they were not checked.
#   tools/check_old_recordings.py BUILD_FOLDER GAME ROMS FOLDER
import hashlib, re, subprocess, sys, tempfile
from pathlib import Path

build, game, roms, folder = sys.argv[1:5]
have = {hashlib.sha256(f.read_bytes()).hexdigest()[:16]: f for f in sorted(Path(folder).rglob('*.ncr'))}


def run(*args):
    got = subprocess.run([f'{build}/naomi-headless', '--game', f'games/{game}/game.cfg', '--roms', roms, '--no-draw', *map(str, args)],
                         capture_output=True, text=True, errors='replace')
    return got.returncode, got.stdout + got.stderr


bad = checked = 0
with tempfile.TemporaryDirectory() as work:
    for line in Path('tests/old_recordings.txt').read_text().splitlines():
        if not line.strip() or line.startswith('#'):
            continue
        sha, of, made_with, state, _, frames = line.split()
        if of != game:
            continue
        if sha not in have:
            print(f'old recordings {game}: {sha[:12]} (build {made_with}) is not in {folder}: NOT CHECKED')
            continue
        older = Path(work) / 'older.ncr'
        code, said = run('--match-replay', have[sha], '--match-older', older)
        ways = {'as it is': have[sha], 'as state version 4': older}
        if code:
            bad += 1
            print(f'  FAILED: not written as an older version: {said[-300:]}')
            del ways['as state version 4']
        for way, file in ways.items():
            code, said = run('--match-replay', file, '--match-seek-test')
            count = re.search(r'match replay: (\d+) frames, in step', said)
            ok = code == 0 and count and count[1] == frames and said.count('seek test: ') >= 4
            bad += not ok
            checked += 1
            print(f'  {sha[:12]} (build {made_with}, state {state}), {way}: ' + (f'{frames} frames the same, and after seeking' if ok else f'FAILED: exit {code}: {said[-400:]}'), flush=True)
print(f'old recordings {game}: {checked} played, {bad} failed')
sys.exit(1 if bad or not checked else 0)
