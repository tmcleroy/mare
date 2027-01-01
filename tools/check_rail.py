#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""The launcher's rail with a gamepad: from every tab, Right goes into the page, Left comes back to that tab, and Up and
Down go through every tab, one at a time.

    tools/check_rail.py [BUILD]     (the launcher built there; two hidden windows at once, a settings folder each)
"""
import os
import re
import shutil
import stat
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

PINNED = [f"pin{n}" for n in range(6)]  # (collections in the left menu: more than fit, so they scroll)
TABS = ["mine", "collections", "recent", "favorites", *PINNED, "replays", "online", "settings"]
SIZES = ["1280x800", "1920x1080"]


def walk(folder, launcher, size, keys):
    """The places the ring went to, in order: rail <tab>, in (a page, or the list beside it), head."""
    home = os.path.join(folder, size)
    shutil.copytree(os.path.join(folder, "home"), home)
    env = dict(os.environ, MARE_HOME=home, MARE_RING_LOG="1", SDL_MAC_BACKGROUND_APP="1", SDL_AUDIO_DRIVER="dummy")
    done = subprocess.run([launcher, "--screenshot", home + ".shot", "--size", size, "--press", keys],
                          env=env, capture_output=True, text=True, timeout=300)
    if done.returncode:
        sys.exit(f"check_rail: the launcher ended with {done.returncode}\n{done.stderr[-2000:]}")
    went = []
    for m in re.finditer(r"^ring (rail \w+|side|page|head) ", done.stderr, re.M):
        one = "in" if m[1] in ("side", "page") or (m[1] == "head" and went and went[-1] == "in") else m[1]
        if not went or went[-1] != one:
            went.append(one)
    return went


def main():
    build = sys.argv[1] if len(sys.argv) > 1 else "build"
    faults = []

    def trip(size):
        # Each tab, from the first: in, and out past the list beside the page; on to the next with the d-pad and A, or the shoulder
        # button. Then the whole rail up and down
        on = "D...A...." if size == SIZES[0] else "]..."
        went = walk(folder, launcher, size, "......L....L....A...." + on.join(["R....L....L....L...."] * len(TABS)) + "U..." * (len(TABS) - 1) + "D..." * (len(TABS) - 1))
        want = [one for tab in TABS for one in (f"rail {tab}", "in", f"rail {tab}")] + [f"rail {tab}" for tab in TABS[-2::-1] + TABS[1:]]
        # (before it is on the first tab the ring is where the launcher opened: in the page)
        went = went[went.index(want[0]):] if want[0] in went else went
        for n in range(max(len(want), len(went))):
            if went[n:n + 1] != want[n:n + 1]:
                faults.append(f"{size}: after {' > '.join(want[max(0, n - 3):n])} it went to {' > '.join(went[n:n + 4]) or 'nothing'}, not {' > '.join(want[n:n + 1]) or 'nothing'}")
                break

    with tempfile.TemporaryDirectory() as folder:
        launcher = shutil.copy(os.path.join(build, "mare-launcher"), folder)
        # (a game that does nothing and a recording of it, so that Recordings has something to go to)
        game = os.path.join(folder, "tekken3")
        with open(game, "w") as f:
            f.write("#!/bin/sh\n")
        os.chmod(game, os.stat(game).st_mode | stat.S_IXUSR)
        kept = os.path.join(folder, "home", "tekken3", "saves", "replays")
        os.makedirs(kept)
        with open(os.path.join(kept, "20260102-030405.bin"), "wb") as f:
            f.write(b"\x2b" + bytes(7) + b"spelunkomp replay 4 mare zn state 1 tekken3" + bytes(4096))
        os.makedirs(os.path.join(folder, "home", "collections"))
        # (the two built-in groups pinned too; a play and a favorite, so that each has something to go to)
        with open(os.path.join(folder, "home", "launcher.ini"), "w") as f:
            f.write("[mare]\npin_recent=1\npin_favorites=1\n\n[games]\nfavorites=tekken3\n")
        os.makedirs(os.path.join(folder, "home", "tekken3", "logs"))
        open(os.path.join(folder, "home", "tekken3", "logs", "game.log"), "w").close()
        for n, pin in enumerate(PINNED):
            with open(os.path.join(folder, "home", "collections", pin + ".json"), "w") as f:
                f.write('{"kind": "collection", "name": "%s", "order": %d, "games": ["tekken3"], "rail": true}' % (pin, n))
        with ThreadPoolExecutor(len(SIZES)) as pool:
            list(pool.map(trip, SIZES))
    for one in faults:
        print("check_rail:", one)
    if faults:
        sys.exit(1)
    print(f"check_rail: {len(TABS)} tabs at {len(SIZES)} sizes: Right goes in, Left comes back, Up and Down reach every tab")


main()
