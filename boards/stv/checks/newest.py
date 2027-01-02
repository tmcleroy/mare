#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""Newest controls on this board (Cabinet::FreshControls), from a moment of the first stage with both players in it (made first, and saved):
  nothing pressed   the option changes nothing
  one press         how many frames after it the picture is first another than without it, off and on: never later with it on, and two
                    frames sooner for most (fewer in a step of the game that runs late)
  a play            both players press things of their own; with it on, and every press two frames later, the game must show the same
                    pictures for as long as it keeps its pace (one step a frame): how many frames that was is told
    BIN=<folder of the programs> boards/stv/checks/newest.py ROMS GAME      (JOBS=4, SHOT=picture.png of the moment)"""
import collections, concurrent.futures, os, pathlib, random, shutil, subprocess, sys, tempfile

roms, game = sys.argv[1:3]
cfg = (pathlib.Path(__file__).resolve().parents[3] / "games" / game / "game.cfg").read_text()
coin = int(next((l.split("=")[1] for l in cfg.splitlines() if l.startswith("check_coin")), "1650"))
env = dict(os.environ, SDL_VIDEODRIVER="dummy", SDL_AUDIODRIVER="dummy", SDL_JOYSTICK_HIDAPI="0", SDL_JOYSTICK_MFI="0", SDL_JOYSTICK_IOKIT="0",
           MARE_CLOCK="1700000000")
SAVE = coin + 2200
home = tempfile.mkdtemp()


def run(folder, frames, more, features):
    said = subprocess.run([os.path.join(os.environ["BIN"], game), "--roms", roms, "--software", "--mute", "--saves", folder, "--settings", folder + "/s.ini",
                           "--frames", str(frames), *more, "--features", "out_of_harm,-run_ahead," + features], env=dict(env, MARE_SHOWN_LOG=folder + "/shown"), capture_output=True, text=True)
    if said.returncode:
        sys.exit(f"{game}: does not run\n{said.stderr[-500:]}")
    return {int(a): b for a, b in (line.split() for line in open(folder + "/shown"))}


def press(f, held, bits, player):
    return ["--press", f"{f}:{held}:{bits}:{player}"]


def play(on, presses, frames):
    with tempfile.TemporaryDirectory() as d:
        for one in pathlib.Path(home).glob("state1.bin*"):
            shutil.copy(one, d)
        shown = run(d, frames, ["--load-slot", "5", *(a for p in presses for a in press(*p))], ("" if on else "-") + "newest_controls")
        return {f - SAVE + 5: h for f, h in shown.items() if f >= SAVE} # (by this run's own frames, as the presses)


coins = [a for f, b, n in ((-40, 4, 5), (0, 4, 5), (10, 8, 5), (50, 8, 5), (40, 16, 6), (200, 32, 6), (400, 32, 6), (600, 32, 6), (800, 32, 6)) for a in ("--system", f"{coin + f}:{n}:{b}")]
shot = ["--shot", f"{SAVE - 10}:{os.environ['SHOT']}"] if os.environ.get("SHOT") else []
run(home, SAVE + 20, [*coins, *(a for f in range(coin + 300, SAVE - 300, 50) for p in (1, 2) for a in press(f, 5, 16, p)), "--save-slot", str(SAVE), *shot], "-newest_controls")

dice = random.Random(1)
long, f = [], 20
while f < 560:
    n = dice.randrange(4, 24)
    long += [(f, n, dice.choice((0, 1, 2, 4, 8, 5, 6, 9, 10)) + 16 * dice.randrange(8), p) for p in (1, 2)]
    f += n
moments = [20 + 23 * n for n in range(5)]
with concurrent.futures.ThreadPoolExecutor(int(os.environ.get("JOBS", "4"))) as pool:
    still = [pool.submit(play, on, [], 160) for on in (0, 1)]
    both = [pool.submit(play, 0, long, 620), pool.submit(play, 1, [(f + 2, *rest) for f, *rest in long], 620)]
    runs = {(f, bit, p, on): pool.submit(play, on, [(f, 10, bit, p)], f + 20) for f in moments for bit in (2, 16) for p in (1, 2) for on in (0, 1)}
    still, both = [one.result() for one in still], [one.result() for one in both]
    runs = {k: v.result() for k, v in runs.items()}
shutil.rmtree(home)


def seen(key):
    return next((n for n in range(20) if key[0] + n in runs[key] and runs[key][key[0] + n] != still[key[3]].get(key[0] + n)), None)


won, later, unseen = collections.Counter(), [], 0
for f, bit, p in sorted({k[:3] for k in runs}):
    off, on = seen((f, bit, p, 0)), seen((f, bit, p, 1))
    if off is None and on is None:
        unseen += 1
    elif on is None or (off is not None and on > off):
        later.append((f, bit, p, off, on))
    else:
        won[(p, off, on)] += 1
apart = next((f for f in sorted(both[0]) if f in both[1] and both[0][f] != both[1][f]), None)
alike = still[0] == still[1] and len(still[0]) > 60
changes = len(set(both[0].values()))
two = sum(n for (p, off, on), n in won.items() if off is not None and off - on == 2)
right = alike and not later and two * 2 > sum(won.values()) and {p for p, _, _ in won} == {1, 2}
print(("ok" if right else "FAIL"), f"{game}: nothing pressed: {'the same' if alike else 'NOT the same'};",
      ", ".join(f"player {p} {off} to {on} frames: {n}" for (p, off, on), n in sorted(won.items(), key=str)) + f"; not seen {unseen}" + (f"; LATER {later}" if later else "") +
      f"; a play: the same {'to its end, 600 frames' if apart is None else f'for {apart} frames'} ({changes} pictures)")
sys.exit(not right)
