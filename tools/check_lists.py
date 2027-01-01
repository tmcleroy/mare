#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""Collections and saved views with a gamepad, in the window and in Big Picture: made, filled, pinned, renamed and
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
START = "......D..U.."
TO_LISTS = START + "]..." * 4  # (the Collections page)
# (a game's menu: Favorite, Change cover, then the collections, then New collection, from the bottom with one Up)
CASES = [
    ("a new collection from a card", {}, [], START + "]...R..D..D....Y.....U..A.......A......", lambda f: [one["games"] for one in f.values()] == [["ikaruga"]]),
    ("a card into a collection", {"a": A, "b": B}, [], START + "]...R..D..D....Y.....U..U..A....", lambda f: f["b"]["games"] == ["raystorm", "ikaruga"] and f["a"] == A | f["a"]),
    ("an uninstalled game from Catalog into a collection", {"a": A, "b": B}, [], START + "]...]...R....Y.....U..U..A....",
     lambda f: len(f["b"]["games"]) == 2 and f["b"]["games"][0] == "raystorm" and f["b"]["games"][1] not in GAMES),
    ("a search from Home as a view: every game, installed or not", {}, [], START + "@600,30;.()..\"tekken\"....@357,200;.().....e......",
     lambda f: [(one["from"], one["search"]) for one in f.values()] == [("all", "tekken")]),
    ("out of one, from the list open; the rest of the file as it was", {"a": A | {"rail": True}}, [], START + "]..." * 5 + "R....Y.....U..U..A....",
     lambda f: f["a"]["games"] == ["not-in-this-build", "ikaruga"] and f["a"]["later"] == {"x": [1]}),
    ("pinned to both places", {"a": A}, [], TO_LISTS + "R....Y.....A...D..A....", lambda f: f["a"]["rail"] and f["a"]["home"]),
    ("the dots on a card, with the ring on View first", {"a": A, "b": B}, [], TO_LISTS + "R....R...A.....A....", lambda f: f["a"]["rail"] and not f["b"].get("rail")),
    ("renamed", {"a": A}, [], TO_LISTS + "R....Y.....D..D..A......U....A..\"Zed\".e......", lambda f: "Zed" in f["a"]["name"] and f["a"]["games"] == A["games"]),
    ("Delete, Cancel", {"a": A, "b": B}, [], TO_LISTS + "R....Y.....U..A.......A.....", lambda f: len(f) == 2),
    ("Delete", {"a": A, "b": B}, [], TO_LISTS + "R....Y.....U..A.......R..A.....", lambda f: list(f) == ["b"]),
    ("Big Picture: into a collection", {"a": A, "b": B}, ["--big-picture"], "......D..R..R..A....D..A......", lambda f: f["b"]["games"] == ["raystorm", "ikaruga"]),
    ("Big Picture: a new collection", {}, ["--big-picture"], "......D..R..R..A....A......A......", lambda f: [one["games"] for one in f.values()] == [["ikaruga"]]),
    ("Big Picture: a view from the filters", {}, ["--big-picture"], "......X....D..D..D..D..D..A..U..U..U..U..U..U..U..U..D..A......A......",
     lambda f: [one["kind"] for one in f.values()] == ["view"] and any(one["in"] for one in f.values())),
    ("Big Picture: a view from Catalog", {}, ["--big-picture"], "......U..R..A..D..X....D..D..D..D..D..A..U..U..U..U..U..U..U..U..D..A......A......",
     lambda f: [one["kind"] for one in f.values()] == ["view"] and [one["from"] for one in f.values()] == ["missing"]),
    ("Big Picture: pinned", {"a": A, "b": B}, ["--big-picture"], "......U..R..R..A....X....A...D..A....", lambda f: f["a"]["rail"] and f["a"]["home"]),
    ("Big Picture: deleted", {"a": A, "b": B}, ["--big-picture"], "......U..R..R..A....X....U..D..D..D..D..A....D..A.....", lambda f: list(f) == ["b"]),
    ("a view left as it is", {"v": V | {"rail": True, "home": True}}, [], START + "]..." * 5 + "R....", lambda f: f["v"]["in"] == V["in"] and f["v"]["sort"] == "released"),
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
                f.write("[mare]\nbig_tab=my_games\nfilters=0\n")
            for one, what in files.items():
                with open(os.path.join(lists, one + ".json"), "w") as f:
                    json.dump(what, f)
            env = dict(os.environ, MARE_HOME=home, SDL_MAC_BACKGROUND_APP="1", SDL_AUDIO_DRIVER="dummy")
            shot = os.path.join(os.environ.get("SHOTS", folder), f"lists{n}")
            done = subprocess.run([launcher, "--screenshot", shot, "--size", "1280x800", *more, "--press", keys], env=env, capture_output=True, text=True, timeout=120)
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
