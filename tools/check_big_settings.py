#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""MARE's Settings in Big Picture with a gamepad: the cog opens them, every part is reached, Right goes into it and Left
comes back to the list; moving over the places at the top opens none of them, A does; a switch is kept, and B goes back to the cog, which opens them again. On a Mac also a new version (made
up): its notice under the cog opens Help with a gamepad, and without one the same presses do not.

    tools/check_big_settings.py [BUILD]     (the launcher built there; two hidden windows at once, a settings folder each)
"""
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

PARTS = ["General", "Games", "Controls", "Pictures and scenes", "Backups", "Help"]
SIZES = ["1280x800", "1920x1080"]
COG = "......U..R..R..R..R..R..R..A......"  # (from My Games: two tabs on, Search, Filter, Sort, the cog)
SWITCH = "R...D..D..D..D..D..D..D..A....."  # (Live preview in Big Picture)
DISCORD = "R...D..D..D..D..D..D..D..D..A....."  # (Join Discord button, the row after it)


def main():
    build = sys.argv[1] if len(sys.argv) > 1 else "build"
    faults, tabs, discord = [], {}, {}
    with tempfile.TemporaryDirectory() as folder:
        launcher = shutil.copy(os.path.join(build, "mare-launcher"), folder)
        game = os.path.join(folder, "tekken3")  # (a program that does nothing)
        with open(game, "w") as f:
            f.write("#!/bin/sh\n")
        os.chmod(game, 0o755)

        def run(size, name, keys, program=launcher, more={}):
            home = os.path.join(folder, f"{size}-{name}")
            os.makedirs(home)
            ini = os.path.join(home, "launcher.ini")
            with open(ini, "w") as f:
                f.write("[mare]\nbig_tab=my_games\n")
            env = dict(os.environ, MARE_HOME=home, MARE_RING_LOG="1", SDL_MAC_BACKGROUND_APP="1", SDL_AUDIO_DRIVER="dummy", **more)
            done = subprocess.run([program, "--screenshot", home + ".shot", "--size", size, "--big-picture", "--press", keys],
                                  env=env, capture_output=True, text=True, timeout=300)
            if done.returncode:
                sys.exit(f"check_big_settings: the launcher ended with {done.returncode}\n{done.stderr[-2000:]}")
            with open(ini) as f:
                kept = f.read()
            live = re.search(r"^live=(\d)", kept, re.M)
            found = re.search(r"^discord=(\d)", kept, re.M)
            discord[size, name] = found and found[1]
            tabs[size, name] = re.search(r"^big_tab=(\w*)", kept, re.M)[1]
            went = []
            for m in re.finditer(r"^ring (\w+) \S+ \d+ (.+)$", done.stderr, re.M):
                if not went or went[-1] != (m[1], m[2]):
                    went.append((m[1], m[2]))
            return went, live and live[1]

        def places(size):  # (over every place at the top and back changes nothing; A opens the one the ring is on)
            for name, keys, want in (("over", "......U..L..L..R..R..R..R..L..L..D....", "my_games"), ("press", "......U..L..L..A....R..R..R..R..R..D....", "recent")):
                run(size, name, keys)
                if tabs[size, name] != want:
                    faults.append(f"{size}: the places at the top ({name}): on {tabs[size, name]}, not {want}")

        def trip(size):
            places(size)
            for n, part in enumerate(PARTS):
                # (from the top: past the first part's headings, General's three)
                keys = COG + ("D.." * (3 + n) + "A....." if n else "") + "R....L....."
                went, _ = run(size, f"part{n}", keys)
                if went[-3:] != [("side", part), ("page", part), ("side", part)]:
                    faults.append(f"{size}: {part}: the ring went {went[-4:]}")
            if (live := run(size, "once", COG + SWITCH)[1]) != "0":
                faults.append(f"{size}: the switch is {live}, not off")
            run(size, "discord", COG + DISCORD)
            run(size, "discord-again", COG + DISCORD + "B......A......" + DISCORD)
            if (kept := (discord[size, "once"], discord[size, "discord"], discord[size, "discord-again"])) != (None, "0", "1"):
                faults.append(f"{size}: the Join Discord button's switch is kept as {kept}, not left alone, off, then on")
            if (live := run(size, "again", COG + SWITCH + "B......A......" + SWITCH)[1]) != "1":
                faults.append(f"{size}: after B and the cog again the switch is {live}, not on")

        def news():  # (an app with the launcher in it, and a list of releases with a later version)
            top = os.path.join(folder, "news", "MARE.app", "Contents", "MacOS")
            new = os.path.join(folder, "new", "MARE.app", "Contents", "MacOS")
            os.makedirs(top), os.makedirs(new)
            for one in (launcher, game):
                shutil.copy(one, top)
            with open(os.path.join(new, "mare-launcher"), "w") as f:
                f.write("new")
            subprocess.run([sys.executable, "recomp-common/launcher/make_update.py", os.path.join(folder, "new", "MARE.app"), os.path.join(folder, "MARE-macOS.zip"),
                            "--platform", "macos", "--version", "9.0.0"], check=True, capture_output=True)
            assets = [{"name": n, "browser_download_url": f"file://{folder}/{n}"} for n in ("update-macos.txt", "MARE-macOS.zip")]
            with open(os.path.join(folder, "releases.json"), "w") as f:
                json.dump([{"tag_name": "v9.0.0", "draft": False, "prerelease": True, "html_url": "https://example.org/", "assets": assets}], f)
            keys = "......................U..R..R..R..R..R..R..D..A..........."
            for name, env, want in (("news", {"RECOMP_UPDATE_RELEASES": f"file://{folder}/releases.json"}, True), ("none", {}, False)):
                went, _ = run("1280x800", name, keys, os.path.join(top, "mare-launcher"), env)
                if (("side", "Help") in went) != want:
                    faults.append(f"a new version ({name}): the ring went {went[-4:]}")

        with ThreadPoolExecutor(len(SIZES)) as pool:
            list(pool.map(trip, SIZES))
        if sys.platform == "darwin":
            news()
    for one in faults:
        print("check_big_settings:", one)
    if faults:
        sys.exit(1)
    print(f"check_big_settings: {len(PARTS)} parts at {len(SIZES)} sizes: opened, gone into, come back from; B goes back to the cog")


main()
