#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""A game started by Play, in the window and in Big Picture, is told of its downloaded cover (RECOMP_COVERS): Side art shows it.

    tools/check_covers_told.py [BUILD]     (the launcher built there; a program that only writes down what it was told
                                            stands in for the game. Needs ../stv-roms/groovef.zip: without it, skipped)
"""
import os
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

ROM = os.path.abspath("../stv-roms/groovef.zip")
WAYS = {"window": ("." * 70 + "@1042,488;()" + "." * 60, []), "big": ("." * 70 + "A" + "." * 60, ["--big-picture"])}


def main():
    build = sys.argv[1] if len(sys.argv) > 1 else "build"
    if not os.path.exists(ROM):
        print("check_covers_told: skipped, no", ROM)
        return
    faults = []
    with tempfile.TemporaryDirectory() as folder:
        launcher = shutil.copy(os.path.join(build, "mare-launcher"), folder)
        game = os.path.join(folder, "groovef")
        with open(game, "w") as f:
            f.write('#!/bin/sh\ncase "$*" in *--preview*|*--list-features*) exit 0;; esac\necho "covers=$RECOMP_COVERS" >> "$MARE_HOME/told"\n')
        os.chmod(game, 0o755)

        def play(way):
            keys, more = WAYS[way]
            home = os.path.join(folder, way)
            cover = os.path.join(home, "covers", "downloaded", "groovef.png")
            os.makedirs(os.path.dirname(cover))
            shutil.copy("assets/icon/png/icon-256.png", cover)
            with open(os.path.join(home, "launcher.ini"), "w") as f:
                f.write(f"[mare]\nbig_tab=my_games\nfilters=0\npick=groovef\n[game.groovef]\nrom={ROM}\n[launcher]\npreset_chosen.groovef=1\n")
            env = dict(os.environ, MARE_HOME=home, SDL_MAC_BACKGROUND_APP="1", SDL_AUDIO_DRIVER="dummy")
            subprocess.run([launcher, "--screenshot", os.environ.get("SHOT", home) + "-" + way, "--size", "1280x800", *more, "--press", keys], env=env,
                           capture_output=True, timeout=120, check=True)
            told = os.path.join(home, "told")
            said = open(told).read().strip() if os.path.exists(told) else "(Play did not start it)"
            if said != "covers=" + cover:
                faults.append(f"{way}: {said}")
        with ThreadPoolExecutor(2) as pool:
            list(pool.map(play, WAYS))
    for one in faults:
        print("check_covers_told:", one)
    if faults:
        sys.exit(1)
    print("check_covers_told: the window and Big Picture tell a game its cover")


if __name__ == "__main__":
    main()
