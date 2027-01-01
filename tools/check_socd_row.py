#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""The SOCD cleaner's row on a NAOMI game's Controls tab, as a player with a gamepad uses it. In one run of the window
program (hidden) a virtual gamepad (--pad-script) goes through the row's four choices in the menu, and after each holds
left+right, up+down and down+right in the game: what the game was given (--hash-log) must be what the choice says, at once.
settings.ini must have the last choice. The run's recordings, which have the choices changed in the middle, are then played
by the headless program (the same hash at every frame) and in the window with the cleaner off and with 4-way (in step
with the hashes the recording has).
Usage: tools/check_socd_row.py NAOMI_ROMS GAME...   (naomi/build/<id>/<id> and naomi-headless, as naomi's make GAME=<id>
builds them; KEEP=FOLDER: the files left there)"""
import os
import pathlib
import re
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
RIGHT, LEFT, DOWN, UP, START = 0x0400, 0x0800, 0x1000, 0x2000, 0x8000
WAYS = RIGHT | LEFT | DOWN | UP
CHOICES = ["Off", "Neutral", "Hit box", "4-way"]
# (what left+right, up+down and down+right come out as; 4-way: either one alone, both pressed together)
WANTED = [
    [{LEFT | RIGHT}, {UP | DOWN}, {DOWN | RIGHT}],
    [{0}, {0}, {DOWN | RIGHT}],
    [{0}, {UP}, {DOWN | RIGHT}],
    [{0}, {0}, {DOWN, RIGHT}],
]
HELD = ["dpleft+dpright*40", "dpup+dpdown*40", "dpdown+dpright*40"]


def run(cmd, timeout=900):
    env = dict(os.environ, MARE_HIDDEN_WINDOW="1", SDL_AUDIO_DRIVER="dummy", RECOMP_MENU_BUTTON="guide")
    done = subprocess.run([str(c) for c in cmd], env=env, cwd=ROOT / "naomi", capture_output=True, text=True, errors="replace", timeout=timeout)
    return done.stdout + done.stderr


def check(roms, game, home):
    build = ROOT / "naomi" / "build" / game
    cfg = (ROOT / "naomi/games" / game / "game.cfg").read_text()
    start = int((re.search(r"^title_frame\s*=\s*(\d+)", cfg, re.M) or [0, "1400"])[1]) + 100
    # a play begun (free play, Start; A through what follows), then each choice in turn
    steps = [f"frame:{start}"] + ["start", "wait:60"] * 3 + ["a", "wait:50"] * 24
    for n in range(len(CHOICES)):
        steps += ["start+back", "wait:20", "tab:Controls", "seek:SOCD cleaner", "look"] + (["dpright", "wait:6", "look"] if n else [])
        steps += ["start+back", "wait:30", "look"]
        # (a marker before each: B, then what is held)
        for held in HELD:
            steps += ["b*6", "wait:10", held, "wait:10"]
    steps += ["wait:120", "quit"]
    (home / "settings.ini").write_text("[features]\nfree_play=1\nmatch_replays=1\n")
    log = home / "played.txt"
    out = run([build / game, "--mute", "--settings", home / "settings.ini", "--saves", home / "saves", "--roms", roms, "--window-size", "1280x800",
               "--hash-log", log, "--pad-script", ",".join(steps)])
    (home / "played.out").write_text(out)
    fails = [f"{game}: {line}" for line in out.splitlines() if line.startswith("pad-script: not found")]
    looks = [line for line in out.splitlines() if line.startswith("pad-script: look: ")]
    rows = [line for line in looks if "row=SOCD cleaner" in line]
    if len(rows) != 7 or any(f"= {CHOICES[n // 2]}" not in rows[n] for n in range(len(rows))):
        fails.append(f"{game}: the row's choices: {rows}")
    if sum("menu closed" in line for line in looks) != len(CHOICES):
        fails.append(f"{game}: the menu was not closed each time")
    played = [line.split() for line in log.read_text().splitlines()]
    given = [int(line[1], 16) for line in played]
    # the last 12 markers (B's bit alone), and the directions in the frames after each, up to the next
    button = None
    for bit in (0x0200, 0x0100, 0x0080, 0x0040, 0x0020, 0x0010):
        rises = [i for i in range(1, len(given)) if given[i] == bit and given[i - 1] == 0]
        after = [i for i in rises if i > len(given) - 1800]
        if len(after) == 12:
            button, marks = bit, after
    if button is None:
        fails.append(f"{game}: no 12 presses of B in the log")
    else:
        for n in range(12):
            until = marks[n] + 66
            ways = {}
            for i in range(marks[n], min(until, len(given))):
                ways[given[i] & WAYS] = ways.get(given[i] & WAYS, 0) + 1
            choice, kind = divmod(n, 3)
            # (held 40 turns: 35 frames or more, and no other direction even for one)
            main = max((w for w in ways if w), key=lambda w: ways[w], default=0)
            good = set(ways) - {0} <= WANTED[choice][kind] and (main in WANTED[choice][kind]) and (not main or ways[main] >= 35)
            what = ("left+right", "up+down", "down+right")[kind]
            names = " + ".join(k for k, b in (("left", LEFT), ("right", RIGHT), ("up", UP), ("down", DOWN)) if main & b) or "neither"
            print(f"{game}: {CHOICES[choice]}: {what} gives {names}" + (f" for {ways[main]} frames" if main else ""))
            if not good:
                fails.append(f"{game}: {CHOICES[choice]}: {what}: {({hex(k): v for k, v in ways.items()})}")
    ini = (home / "settings.ini").read_text()
    if not re.search(r"^socd\s*=\s*\S*3\b|^socd\s*=\s*.*4", ini, re.M):
        fails.append(f"{game}: settings.ini: {re.findall(r'^socd.*', ini, re.M)}")
    print(f"{game}: settings.ini has {re.findall(r'^socd.*', ini, re.M)}")
    # the recordings
    hashes = [line[3].lower() for line in played]
    files = sorted((home / "saves").rglob("*.ncr"))
    if not files:
        fails.append(f"{game}: no recording kept: {re.findall(r'replay: .*', out)[-3:]}")
    for file in files:
        said = run([build / "naomi-headless", "--game", f"games/{game}/game.cfg", "--roms", roms, "--no-draw", "--match-replay", file, "--match-log", home / "again.txt"])
        count = int((re.findall(r"match replay: (\d+) frames", said) or ["0"])[0])
        again = [line.split()[1].lower() for line in (home / "again.txt").read_text().splitlines()][:count]
        at = next((i for i, h in enumerate(hashes) if again and hashes[i:i + 50] == again[:50]), None)
        ok = count > 0 and at is not None and hashes[at:at + count] == again
        changes = sum(1 for m in (marks if button else []) if at is not None and at <= m < at + count)
        print(f"{game}: {file.name}: {count} frames, {changes} of the 12 presses in it, headless: {'the same at every frame' if ok else 'DIFFERS'}")
        if not ok:
            fails.append(f"{game}: {file.name}: headless, {count} frames, found at {at}: {said[-400:]}")
        for value in ("0", "3"):
            (home / "watch.ini").write_text(f"[features]\nsocd={value}\nmatch_replays=0\n")
            said = run([build / game, "--mute", "--settings", home / "watch.ini", "--saves", home / f"watch{value}", "--roms", roms, "--match-replay", file,
                        "--pad-script", f"wait:{count + 150},quit"], timeout=count / 60 + 120)
            # (the recording's own hashes, compared as it plays: match_replay.cpp)
            same = f"replay: over after {count} frames, in step" in said and "DIFFERENTLY" not in said
            print(f"{game}: {file.name}: in the window with the cleaner {CHOICES[int(value)]}: {'in step to the end' if same else 'DIFFERS'}")
            if not same:
                fails.append(f"{game}: {file.name}: window, cleaner {value}: {said[-400:]}")
    return fails


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return 2
    sys.stdout.reconfigure(line_buffering=True)
    roms, fails = pathlib.Path(sys.argv[1]).resolve(), []
    for game in sys.argv[2:]:
        with tempfile.TemporaryDirectory(prefix="mare-socd-") as folder:
            home = pathlib.Path(os.environ.get("KEEP", folder)) / game
            home.mkdir(parents=True, exist_ok=True)
            fails += check(roms, game, home)
    for fail in fails:
        print("FAIL", fail)
    print("check-socd-row:", "ok" if not fails else f"{len(fails)} failed", f"({' '.join(sys.argv[2:])})")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
