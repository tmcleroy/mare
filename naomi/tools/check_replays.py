#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
# Save all replays (port/match_replay.h): a game played with controls at random keeps its plays by itself, and each kept one,
# played again from its file in a run of its own, has the whole game's hash of every frame as it was played; then sought, stepped
# back, rewound and taken over, it is still in step. Played plainly, with the pad's axes, guns and keys at random too, and taken
# back two seconds every twelve as rewind does. No window.
#   tools/check_replays.py BUILD_FOLDER GAME ROMS [FRAMES [START_FRAME]]       (KEEP=FOLDER: the files left there;
#   RECORD_FEATURES=slowdown_off=1: also on as it is recorded, and not where it is played: the recording must bring it)
import os, re, subprocess, sys, tempfile
from pathlib import Path

build, game, roms = sys.argv[1:4]
frames = int(sys.argv[4]) if len(sys.argv) > 4 else 9000
begin = int(sys.argv[5]) if len(sys.argv) > 5 else 2400
env = dict(os.environ, MARE_TOOL_TIMES='1')


def run(*args, more=''):
    got = subprocess.run([f'{build}/naomi-headless', '--game', f'games/{game}/game.cfg', '--roms', roms, '--no-draw', '--features', 'free_play' + more, *map(str, args)], env=env,
                         capture_output=True, text=True, errors='replace')
    return got.returncode, got.stdout + got.stderr


def lines(path):
    return [line.split() for line in path.read_text().splitlines()]


bad = 0
with tempfile.TemporaryDirectory(dir=os.environ.get('TMPDIR')) as folder:
    work = Path(os.environ.get('KEEP', folder))
    for way, more in {'plain': [], 'extras': ['--match-extras'], 'rewind': ['--match-rewind']}.items():
        kept = work / way
        kept.mkdir(parents=True, exist_ok=True)
        starts = [x for at in range(begin, frames, 400) for x in ('--press', f'{at}:6:0x8000')]
        code, said = run('--frames', frames, '--random', f'7:{begin + 60}:1', *starts, *more, '--match-record', kept, '--match-log', work / f'{way}.txt',
                         more=''.join(',' + f for f in os.environ.get('RECORD_FEATURES', '').split(',') if f))
        if code:
            sys.exit(f'replays {game} {way}: stopped: {said[-800:]}')
        were = dict(lines(work / f'{way}.txt'))
        took = [float(ms) for ms in re.findall(r"a play's start kept: ([\d.]+) ms", said)]
        files = sorted(kept.glob('*.ncr'))
        print(f'replays {game} {way}: {len(files)} kept; the start copied in {max(took, default=0):.1f} ms at most', flush=True)
        if not files:
            print('  ' + ' | '.join(re.findall(r'replay: .*', said)[-3:]))
        bad += not files
        for file in files:
            log = work / 'again.txt'
            code, said = run('--match-replay', file, '--match-log', log)
            again = lines(log)
            count = int((re.findall(r'match replay: (\d+) frames', said) or ['0'])[0])
            wrong = [f for f, h in again[:count] if were.get(f) != h]
            seek, words = run('--match-replay', file, '--match-seek-test')
            ok = code == 0 and seek == 0 and count and len(again) >= count and not wrong
            bad += not ok
            print(f'  {file.name}: {count} frames, {file.stat().st_size / 1e6:.1f} MB: ' + ('the same at every frame, and after seeking' if ok else
                  f'DIFFERS: exit {code}, {len(wrong)} frames wrong, first {wrong[:1]}; seeking {seek}: {(said + words)[-500:]}'), flush=True)
sys.exit(1 if bad else 0)
