#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""docs/SETS.md, the ROM set each game needs, from the games' own game.cfg files. --check: fails when it is out of date."""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
HEAD = """# The ROM set of each game

MARE has no game in it: you need your own copy of each game's set. They are the sets of MAME (0.289 was used), as `.zip` or `.7z`,
**found by their names**: `tekken3.zip` is found, `Tekken 3 (World).zip` is not. The files inside are told by their contents.

- **Board's set**: needed too when the game's set doesn't have the board's own files in it (a "split" or "merged" collection has them
  apart). Put it in the same folder.
- **Merged collections**: a game kept inside another version's set is found there too (Bloody Roar in `beastrzr.zip`, say).
- **Disc or card**: a `.chd`, in a folder named after the set beside the zip, as MAME has it: `ikaruga.zip` and `ikaruga/gdl-0010.chd`.
- Capcom's ZN games (board's set `coh1000c` or `coh3002c`) use `qsound.zip` beside them for the sound's true stereo. They play without it.
- Another version of the same game is another set, and is refused: the launcher says so on the game's page.
- The Sega NAOMI and Atomiswave games need no BIOS file.

This page is made by `tools/set_list.py` from the games' settings.

| Game | Version | Set | Board's set | Disc or card |
|---|---|---|---|---|
"""


def rows():
    for top in ("games", "naomi/games"):
        for cfg in sorted((ROOT / top).glob("*/game.cfg")):
            text = cfg.read_text(encoding="utf-8")

            def value(key):
                found = re.search(rf"^{key}\s*=\s*(.+?)\s*$", text, re.M)
                return found.group(1) if found else ""

            card = re.search(r"^file = card \S+ \S+ (\S+\.chd):", text, re.M)
            disc = value("gdrom") or (f"{value('rom_set')}/{card.group(1)}" if card else "")
            others = " and ".join(f"`{name}`" for name in value("rom_parent").split())
            yield value("name"), value("rom_name"), f"`{value('rom_set')}`", others, f"`{disc}`" if disc else ""


page = HEAD + "".join("| " + " | ".join(row) + " |\n" for row in sorted(rows(), key=lambda row: row[0].lower()))
out = ROOT / "docs/SETS.md"
if "--check" in sys.argv:
    if not out.exists() or out.read_text(encoding="utf-8") != page:
        sys.exit("docs/SETS.md is out of date: run tools/set_list.py")
    print("set list: up to date")
else:
    out.write_text(page, encoding="utf-8")
    print(f"wrote {out.relative_to(ROOT)}: {page.count(chr(10)) - HEAD.count(chr(10))} games")
