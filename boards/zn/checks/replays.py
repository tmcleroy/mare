#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# Save all replays: a game played with controls at random keeps its plays by itself, and each kept play, played again in a run of
# its own, has the board's state hash of every frame as it was played. Played plainly, with run-ahead, with Early frame and with
# rewind held now and then, and with Newest controls where a game has it; no window, no sound. Every run starts from the Enhanced preset
# (its settings file is new) with Save all recordings on. In the ways of KEEPS the frames run ahead must be kept as the game's own, not run again:
# none kept is a failure, as nothing else would show it (the game plays the same, only slower).
#   boards/zn/checks/replays.py BUILD_FOLDER GAME ROMS [FRAMES] [WAY...]      (KEEP=FOLDER: the files left there; REPLAYS_TIMEOUT=SECONDS a run)
#   FEATURES=ID=V,...: on where the plays are kept, not where they are played again (Slowdown: Off: the recording's own)
import os, random, re, struct, subprocess, sys, tempfile
from pathlib import Path

build, game, roms = sys.argv[1:4]
frames = int(sys.argv[4]) if len(sys.argv) > 4 else 9000
WAYS = {'plain': '', 'ahead1': ',run_ahead=1', 'ahead2': ',run_ahead=2', 'early': ',early_frame=1', 'rewind': ',rewind=1',
        'newest': ',newest_controls=1,draw_at_once=1', 'less': ',one_frame_less=1',
        'usual': ',run_ahead=1,rewind=1,input_lag=1,gadgets=1'}
KEEPS = ('ahead1', 'ahead2', 'less', 'usual')
# (Newest controls: only in the games that have it, Tekken Tag's source being Tekken 3's)
source = Path('games') / ('tekken3' if game == 'tektagt' else game) / 'src'
has_newest = source.is_dir() and any('game.controlsWait = ' in f.read_text() for f in source.iterdir() if f.is_file())
# (One frame less runs a frame ahead only in the games that draw on the picture they show)
one_picture = source.is_dir() and any('onePicture = true' in f.read_text() for f in source.iterdir() if f.is_file())
ways = sys.argv[5:] or [way for way in WAYS if (way != 'newest' or has_newest) and (way != 'less' or one_picture)]
cfg = dict(re.findall(r'^(\w+) = (.*)$', Path(f'games/{game}/game.cfg').read_text(), re.M))
env = dict(os.environ, MARE_CLOCK='1798000000', SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy', SDL_JOYSTICK_HIDAPI='0', SDL_JOYSTICK_MFI='0',
           SDL_JOYSTICK_IOKIT='0', MARE_TOOL_TIMES='1')
REWIND = 0
for name, bit in re.findall(r'(k\w+Bit) = (0x[0-9A-Fa-f]+|1u? << \d+)', Path('frontend/bindings.h').read_text()):
    if name == 'kRewindBit':
        REWIND = eval(bit.replace('u', ''))
assert REWIND


def presses(way):
    """Player 1 at random from the first coin on; Start now and then, for a continue"""
    r = random.Random(f'{game}{way}')
    coin = int(cfg.get('check_coin', 900))
    out = []
    for at in (coin - 40, coin):
        out += ['--system', f'{at}:6:0x4']
    at = coin + 40
    while at < frames:
        n = r.randint(3, 20)
        out += ['--press', f'{at}:{n}:{r.choice((0, 1, 2, 4, 8, 5, 6, 9, 10)) | r.randrange(8) << 4}']
        at += n
    for at in range(coin + 40, frames, 211):
        out += ['--system', f'{at}:6:0x10']
    if way == 'rewind':
        for at in range(coin + 1500, frames, 701):
            out += ['--press', f'{at}:{r.randint(5, 90)}:{REWIND:#x}']
    return out


# (a run that goes on past this is stopped and the check fails, saying which: REPLAYS_TIMEOUT seconds, 1200 by default)
LIMIT = float(os.environ.get('REPLAYS_TIMEOUT', '1200'))


def run(work, name, features, *more):
    (work / name).mkdir()
    log = work / f'{name}.txt'
    try:
        got = subprocess.run([f'{build}/{game}', '--roms', roms, '--software', '--mute', '--saves', str(work / name), '--settings', str(work / f'{name}.ini'),
                              '--features', 'free_play=1' + features, '--state-log', str(log), *more], env=env, capture_output=True, text=True,
                             errors='replace', timeout=LIMIT)
    except subprocess.TimeoutExpired as late:
        said = (late.stdout or b'') + (late.stderr or b'')
        said = said.decode(errors='replace') if isinstance(said, bytes) else said
        sys.exit(f'replays {game}: {name} still running after {LIMIT:.0f} s, stopped: {said[-600:]}')
    (work / f'{name}.log').write_text(got.stdout + got.stderr)
    if got.returncode and '--replay-test' not in more:
        sys.exit(f'replays {game}: {name} stopped: {(got.stdout + got.stderr)[-600:]}')
    return [line.split() for line in log.read_text().splitlines()], got.stderr + got.stdout


bad = 0
with tempfile.TemporaryDirectory(dir=os.environ.get('TMPDIR')) as folder:
    work = Path(os.environ.get('KEEP', folder))
    work.mkdir(parents=True, exist_ok=True)
    for way in ways:
        played, said = run(work, way, WAYS[way] + ',match_replays=1' + (',' + os.environ['FEATURES'] if os.environ.get('FEATURES') else ''), '--frames', str(frames), *presses(way))
        were = dict(played)  # (a frame gone back to and played again: as it was last)
        took = [float(ms) for ms in re.findall(r"a play's start kept: ([\d.]+) ms", said)]
        size = re.findall(r"a play's start kept: .*\(([\d.]+) MB\)", said)
        kept = sorted((work / way / 'replays').glob('*.bin'))
        print(f'replays {game} {way}: {len(kept)} kept; the start {size[0] if size else "?"} MB, copied in {max(took, default=0):.1f} ms at most')
        bad += not kept
        if way in KEEPS:
            count = sum(int(n) for n in re.findall(r'run-ahead: (\d+) frames kept', said))
            print(f'  frames run ahead and kept: {count}' + ('' if count else ': NONE, each was run again'))
            bad += not count
        for n, file in enumerate(kept):
            data = file.read_bytes()
            length, = struct.unpack_from('<Q', data)
            when, count, body = struct.unpack_from('<qQQ', data, 8 + length)
            again, said = run(work, f'{way}-{n}', '', '--replay', str(file), '--frames', str(count + 30))
            start = next((i for i, (f, _) in enumerate(again) if i and int(f) != int(again[i - 1][0]) + 1), 0)
            lines = again[start:start + count]
            wrong = [f for f, h in lines if were.get(f) != h]
            note = re.findall(r'replay: (?:not as recorded.*|ended.*)', said)
            ok = len(lines) == count and not wrong and not any('ot as' in one for one in note)
            # (the viewer: sought, stepped back, rewound, a side taken over and given back, every frame as it first was)
            _, tested = run(work, f'{way}-{n}-viewer', '', '--replay', str(file), '--replay-test', '--frames', '1000000')
            viewer = 'replay test: passed' in tested
            ok = ok and viewer
            note += [] if viewer else re.findall(r'replay test: .*', tested)
            bad += not ok
            print(f'  {file.name}: {count} frames, {len(data) / 1e6:.2f} MB: ' + ('the same at every frame, and in the viewer' if ok else f'DIFFERS: {len(lines)} seen, {len(wrong)} wrong, first {wrong[:1]}, {note}'))
sys.exit(1 if bad else 0)
