#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""Every game says when it went into MARE (game.cfg's `added`), or the launcher's Date added sort puts a new one last.

    tools/check_added.py        (the NAOMI games MARE began with have no date: they are the oldest)
"""
import pathlib
import re
import sys

FIRST = set("""ausfache bdrdown crzytaxi cspike cvs2 cvs2mf doa2m dolphin fotns ggisuka ggxx ggxxac hotd2 ikaruga initdexp kofnw kofxi mbaa mslug6
mvsc2 ngbc pjustic pstone2 psyvar2 rumblef rumblef2 samsptk senko sfz3u totd trizeal undefeat vf4 vtennis2 zombrvn""".split())
root = pathlib.Path(__file__).resolve().parent.parent
configs = sorted(root.glob("games/*/game.cfg")) + sorted(root.glob("naomi/games/*/game.cfg"))
bad = [c.parent.name for c in configs if c.parent.name not in FIRST and not re.search(r"^added = 20\d\d-\d\d-\d\d$", c.read_text(encoding="utf-8"), re.M)]
if bad or not configs:
    sys.exit(f"check_added: no date (added = YYYY-MM-DD in game.cfg): {' '.join(bad) or 'no games found'}")
print(f"check_added: {len(configs)} games, each new one with its date")
