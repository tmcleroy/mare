#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""Every game has a cover, and the launcher's choice of covers knows it: check_covers.py [FOLDER]

Each game (a game.toml in games/ or naomi/games/) names its cover in game.cfg (`cover = A || B`), and has a row for each of
those in launcher/src/cover_list.inc, numbered from 1. The other rows are from 11 on, and name a collection and a file.
Nothing is downloaded: that a name is there, and is the right game's picture, is for a person to look at."""
import collections
import pathlib
import re
import sys

root = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else pathlib.Path(__file__).resolve().parent.parent)
listed = "launcher/src/cover_list.inc"
text = r'"((?:[^"\\]|\\.)*)"'
row = re.compile(r"\{" + text + r", (\d+), " + ", ".join([text] * 4) + r"\},")

wrong = []
rows = collections.defaultdict(list)
for at, line in enumerate((root / listed).read_text(encoding="utf-8").splitlines(), 1):
    if line.startswith("//") or not line.strip():
        continue
    found = row.fullmatch(line.strip())
    if not found:
        wrong.append(f"{listed}:{at}: not a row: {line}")
        continue
    game, number, what, _, collection, name = found.groups()
    number = int(number)
    rows[game].append(number)
    if not what:
        wrong.append(f"{listed}:{at}: {game} {number} doesn't say what it is")
    if number < 11 and (collection or name):
        wrong.append(f"{listed}:{at}: {game} {number}: numbers under 11 are game.cfg's own; the others are from 11 on")
    if number >= 11 and not (collection and name):
        wrong.append(f"{listed}:{at}: {game} {number} has no collection or no name")

games = {toml.parent.name: toml.parent for place in ("games", "naomi/games") for toml in sorted((root / place).glob("*/game.toml"))}
for game, folder in games.items():
    config = folder / "game.cfg"
    said = re.search(r"^cover *=[ \t]*(.*)$", config.read_text(encoding="utf-8"), re.M) if config.is_file() else None
    covers = [name for name in (said.group(1).split("||") if said else []) if name.strip()]
    if not covers:
        wrong.append(f"{config.relative_to(root)}: no cover")
    own = sorted(number for number in rows[game] if number < 11)
    needed = list(range(1, max(1, len(covers)) + 1))
    if own != needed:
        wrong.append(f"{listed}: {game} has rows {own or 'none'} for the covers of its game.cfg, and needs {needed}")
    twice = [number for number, times in collections.Counter(rows[game]).items() if times > 1 and number >= 11]
    if twice:
        wrong.append(f"{listed}: {game} has {twice} twice")
for game in rows.keys() - games.keys():
    wrong.append(f"{listed}: there is no game {game}")
if not games:
    wrong.append("no games found")

if wrong:
    print("\n".join(sorted(wrong)))
    sys.exit(f"check_covers: {len(wrong)} wrong")
print(f"ok: {len(games)} games have a cover, {sum(len(numbers) for numbers in rows.values())} to choose from")
