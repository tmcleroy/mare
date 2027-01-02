#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""Groups (the files still say collections and views) with a gamepad, in the window and in Big Picture: made, filled, pinned, renamed and
deleted, and what the files say afterwards.

    tools/check_lists.py [BUILD]     (the launcher built there; two hidden windows at once, a settings folder each)
"""
import json
import os
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

AT_ONCE = 2  # (launchers)
GAMES = ["ikaruga", "raystorm", "tekken3"]  # (programs that do nothing; by title in this order)
A = {"kind": "collection", "name": "First", "order": 1, "games": ["tekken3", "not-in-this-build", "ikaruga"], "sort": "own", "later": {"x": [1]}}
B = {"kind": "collection", "name": "Second", "order": 2, "games": ["raystorm"], "sort": "own"}
V = {"kind": "view", "name": "Shmups", "order": 3, "from": "all", "in": {"g": ["Shoot 'em up"]}, "sort": "released"}
START = "......R..L.."  # (Games, on the first card)
TO_LISTS = START + "]..."  # (the Groups page)
FIRST = "R....R..R..R..R...."  # (from the left menu past the two built-in groups, View and dots each, to the first of the player's)
# (a game's menu: Favorite, Change cover, then the groups, then New group, from the bottom with one Up)
# (Shoot 'em up's heading, where the page opens at the chosen game; then Save as a group and Enter)
HEADING = "......@170,457;.().....@390,196;.().....e......"
CASES = [
    ("a new group from a card", {}, [], START + "..Y.....U..A.......A......", lambda f: [one["games"] for one in f.values()] == [["ikaruga"]]),
    ("a card into a group", {"a": A, "b": B}, [], START + "..Y.....U..U..A....", lambda f: f["b"]["games"] == ["raystorm", "ikaruga"] and f["a"] == A | f["a"]),
    ("an uninstalled game into a group", {"a": A, "b": B}, [], START + "@400,97;.()....R..L....Y.....U..U..A....",
     lambda f: len(f["b"]["games"]) == 2 and f["b"]["games"][0] == "raystorm" and f["b"]["games"][1] not in GAMES),
    ("a search from Games as a group: every game, installed or not", {}, [], START + "@600,30;.()..\"tekken\"....@357,200;.().....e......",
     lambda f: [(one["from"], one["search"]) for one in f.values()] == [("all", "tekken")]),
    ("a heading of By genre: only its games, as a group", {}, ["my_games=0 3 0"], HEADING, lambda f: [(one["in"], one["from"]) for one in f.values()] == [({"g": ["Shoot 'em up"]}, "my_games")]),
    # (the ring goes to the game that was chosen on Games)
    ("out of one, from the list open; the rest of the file as it was", {"a": A | {"rail": True}}, [], START + "]..." * 2 + "R....Y.....U..U..A....",
     lambda f: f["a"]["games"] == ["tekken3", "not-in-this-build"] and f["a"]["later"] == {"x": [1]}),
    ("pinned; an earlier version's place on Home stays in the file", {"a": A | {"home": True}}, [], TO_LISTS + FIRST + "Y.....A....", lambda f: f["a"]["rail"] and f["a"]["home"]),
    ("the dots on a card, with the ring on View first", {"a": A, "b": B}, [], TO_LISTS + FIRST + "R...A.....A....", lambda f: f["a"]["rail"] and not f["b"].get("rail")),
    ("renamed", {"a": A}, [], TO_LISTS + FIRST + "Y.....D..A......U....A..\"Zed\".e......", lambda f: "Zed" in f["a"]["name"] and f["a"]["games"] == A["games"]),
    ("Delete, Cancel", {"a": A, "b": B}, [], TO_LISTS + FIRST + "Y.....U..A.......A.....", lambda f: len(f) == 2),
    ("Delete", {"a": A, "b": B}, [], TO_LISTS + FIRST + "Y.....U..A.......R..A.....", lambda f: list(f) == ["b"]),
    ("dragged on the page before another", {"a": A, "b": B}, [], TO_LISTS + "@1040,305;.(..@900,400;..@700,300;....)....", lambda f: f["b"]["order"] < f["a"]["order"] and f["a"]["games"] == A["games"]),
    ("dragged in the left menu before another", {"a": A | {"rail": True}, "b": B | {"rail": True}}, [], START + "@50,297;.(..@50,250;..@50,212;....)....", lambda f: f["b"]["order"] < f["a"]["order"]),
    ("dragged, then Escape", {"a": A | {"rail": True}, "b": B | {"rail": True}}, [], START + "@50,297;.(..@50,250;..@50,212;..x..)....", lambda f: f["b"]["order"] > f["a"]["order"]),
    ("Big Picture: into a group", {"a": A, "b": B}, ["--big-picture"], "......D..R..R..A....D..A......", lambda f: f["b"]["games"] == ["raystorm", "ikaruga"]),
    ("Big Picture: a new group", {}, ["--big-picture"], "......D..R..R..A....A......A......", lambda f: [one["games"] for one in f.values()] == [["ikaruga"]]),
    ("Big Picture: a group from the filters", {}, ["--big-picture"], "......X....D..D..D..D..D..A..U..U..U..U..U..U..U..U..D..A......A......",
     lambda f: [one["kind"] for one in f.values()] == ["view"] and any(one["in"] for one in f.values())),
    ("Big Picture: a group of the games not installed", {}, ["--big-picture"], "......X....D..D..D..A..U..U..U..U..U..U..U..U..D..A......A......",
     lambda f: [one["kind"] for one in f.values()] == ["view"] and [one["in"] for one in f.values()] == [{"have": ["Not installed"]}]),
    ("Big Picture: pinned", {"a": A, "b": B}, ["--big-picture"], "......U..R..A....X....A....", lambda f: f["a"]["rail"]),
    ("Big Picture: deleted", {"a": A, "b": B}, ["--big-picture"], "......U..R..A....X....U..D..D..D..D..A....D..A.....", lambda f: list(f) == ["b"]),
    ("a view left as it is", {"v": V | {"rail": True, "home": True}}, [], START + "]..." * 2 + "R....", lambda f: f["v"]["in"] == V["in"] and f["v"]["sort"] == "released"),
]


def main():
    build = sys.argv[1] if len(sys.argv) > 1 else "build"
    only = sys.argv[2:]  # (part of a case's name)
    with tempfile.TemporaryDirectory() as folder:
        launcher = shutil.copy(os.path.join(build, "mare-launcher"), folder)
        for game in GAMES:
            path = os.path.join(folder, game)
            with open(path, "w") as f:
                f.write("#!/bin/sh\n")
            os.chmod(path, 0o755)

        def case(n):
            name, files, more, keys, good = CASES[n]
            home = os.path.join(folder, f"home{n}")
            lists = os.path.join(home, "collections")
            os.makedirs(lists)
            with open(os.path.join(home, "launcher.ini"), "w") as f:
                f.write("[mare]\nbig_tab=my_games\nfilters=0\n" + "".join(one + "\n" for one in more if "=" in one))
            for one, what in files.items():
                with open(os.path.join(lists, one + ".json"), "w") as f:
                    json.dump(what, f)
            env = dict(os.environ, MARE_HOME=home, SDL_MAC_BACKGROUND_APP="1", SDL_AUDIO_DRIVER="dummy")
            shot = os.path.join(os.environ.get("SHOTS", folder), f"lists{n}")
            done = subprocess.run([launcher, "--screenshot", shot, "--size", "1280x800", *(one for one in more if "=" not in one), "--press", keys], env=env, capture_output=True, text=True, timeout=120)
            if done.returncode:
                sys.exit(f"check_lists: the launcher ended with {done.returncode}\n{done.stderr[-2000:]}")
            now = {}
            for one in sorted(os.listdir(lists)):
                with open(os.path.join(lists, one)) as f:
                    now[one[:-5]] = json.load(f)
            return "" if good(now) else f"check_lists: {name}: {json.dumps(now)}"

        chosen = [n for n, one in enumerate(CASES) if not only or any(part in one[0] for part in only)]
        with ThreadPoolExecutor(AT_ONCE) as pool:
            faults = [one for one in pool.map(case, chosen) if one]
    for one in faults:
        print(one)
    if faults:
        sys.exit(1)
    print(f"check_lists: {len(chosen)} ways to make, fill, pin, rename and delete them: the files are right")


main()
