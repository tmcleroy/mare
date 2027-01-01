#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2027 Tommy McLeroy. Part of MARE.
"""The README's picture of every game's title screen (docs/screenshots/titles.jpg), each made from your own ROM set by
the game's program, unseen, at the frame tools/titles.txt names. After adding a game, add its line there and run:

  tools/make_titles.py --programs /Applications/MARE.app/Contents/MacOS --roms ROMS

ROMS holds each set as <id>.zip, or is the launcher's launcher.ini, which says where each is. A title made already
(work/titles/<id>/title.png) is used again: delete it to make it anew. Needs ImageMagick's magick.
"""
import argparse
import concurrent.futures
import os
import pathlib
import re
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
TILE, COLUMNS = (320, 240), 8


def sheet(pictures, out, tile, columns, gap=8, back="#0B0B14"):
    """One picture of them all, `columns` to a row, the last row centred. Each is (file, width, height), drawn at that
    size in the middle of its tile."""
    tw, th = tile
    rows = -(-len(pictures) // columns)
    width, height = columns * (tw + gap) + gap, rows * (th + gap) + gap
    args = ["magick", "-size", f"{width}x{height}", f"xc:{back}"]
    for n, (file, w, h) in enumerate(pictures):
        row, col = divmod(n, columns)
        here = min(columns, len(pictures) - row * columns)
        left = (width - here * (tw + gap) + gap) // 2 + col * (tw + gap)
        args += ["(", str(file), "-alpha", "off", "-resize", f"{w}x{h}!", ")", "-geometry",
                 f"+{left + (tw - w) // 2}+{gap + row * (th + gap) + (th - h) // 2}", "-composite"]
    subprocess.run(args + ["-strip", "-quality", "88", str(out)], check=True)
    print(f"make_titles: {out}: {len(pictures)} titles, {width}x{height}")


def sets(where):
    if where.is_dir():
        return lambda game: where / f"{game}.zip"
    found, game = {}, None
    for line in where.read_text().splitlines():
        if line.startswith("["):
            game = line.strip("[]").removeprefix("game.")
        elif line.startswith("rom="):
            found[game] = pathlib.Path(line[4:])
    return found.get


def make(game, program, rom, frame, press):
    folder = ROOT / "work/titles" / game
    picture = folder / "title.png"
    if picture.exists():
        return picture
    if not rom or not rom.exists() or not program.exists():
        return None
    folder.mkdir(parents=True, exist_ok=True)
    args = [program, "--software", "--mute", "--roms", rom, "--saves", folder, "--settings", folder / "settings.ini",
            "--frames", str(int(frame) + 5), "--shot", f"{frame}:{picture}"]
    for held in press:
        args += ["--press", held]
    if (ROOT / "naomi/games" / game).is_dir():
        args.append("--unpaced")
    with open(folder / "make.log", "w") as log:
        subprocess.run(args, stdout=log, stderr=log,
                       env=dict(os.environ, MARE_HIDDEN_WINDOW="1", NAOMICOMP_HIDDEN_WINDOW="1"))
    return picture if picture.exists() else None


def main():
    args = argparse.ArgumentParser()
    args.add_argument("--programs", type=pathlib.Path, required=True)
    args.add_argument("--roms", type=pathlib.Path, required=True)
    args = args.parse_args()
    rom = sets(args.roms)
    names = {}
    for file in [*ROOT.glob("games/*/game.cfg"), *ROOT.glob("naomi/games/*/game.cfg")]:
        names[file.parent.name] = re.search(r"^name = (.*)", file.read_text(), re.M)[1]
    lines = [line.split() for line in (ROOT / "tools/titles.txt").read_text().splitlines() if not line.startswith("#")]
    frames = {game: (frame, press) for game, frame, *press in lines}
    if names.keys() - frames.keys():
        sys.exit(f"make_titles: no line in tools/titles.txt for {', '.join(sorted(names.keys() - frames.keys()))}")
    games = sorted(names, key=lambda g: names[g].lower())
    with concurrent.futures.ThreadPoolExecutor(2) as pool:
        made = dict(zip(games, pool.map(lambda g: make(g, args.programs / g, rom(g), *frames[g]), games)))
    missing = [g for g in games if not made[g]]
    if missing:
        sys.exit(f"make_titles: no title made for {', '.join(missing)} (its program, its set, or work/titles/<id>/make.log)")
    pictures = []
    for game in games:
        w, h = map(int, subprocess.run(["magick", "identify", "-format", "%w %h", str(made[game])], check=True,
                                       capture_output=True, text=True).stdout.split())
        # (the monitor is 4:3, on its side for the vertical games)
        pictures.append((made[game], *(TILE if w > h else (TILE[1] * 3 // 4, TILE[1]))))
    sheet(pictures, ROOT / "docs/screenshots/titles.jpg", TILE, COLUMNS)


main()
