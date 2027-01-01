#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""A menu left open doesn't end a NAOMI or Atomiswave game's online match (the other games' menu can't be opened in one: Esc
asks "Leave the match?" there, and the game goes on), and a player who is gone is still noticed. Two copies of the window
program (hidden) on this machine play a match. A virtual gamepad (--pad-script) leaves the menu open for some 7 seconds,
longer than a match waits for a player it hears nothing from (5): the host's, then the other player's, then both at
once. The match must go on after each, with the same hash at every frame on both sides. Then one side is killed: the
other must say so. The same in a second match with the menu open on the side that is left: said once it closes.
Usage: tools/check_online_menu.py NAOMI_ROMS GAME...   (naomi/build/<id>/<id>, as naomi's make GAME=<id> builds it; about
a minute and a half a game, two windows at once. KEEP=FOLDER: the files left there)"""
import os
import pathlib
import random
import subprocess
import sys
import tempfile
import threading
import time

ROOT = pathlib.Path(__file__).resolve().parent.parent
OPEN = 7.0  # (seconds, at least)
LOST = "Lost the connection"


class Side:
    def __init__(self, home, name, game, roms, steps, net):
        self.hashes, self.said = home / f"{name}.txt", []
        cmd = [ROOT / "naomi/build" / game / game, "--mute", "--settings", home / f"{name}.ini",
               "--saves", home / f"{name}.saves", "--roms", roms, "--window-size", "640x480", "--net-name", name, "--net-service", "off",
               "--hash-log", self.hashes, "--pad-script", ",".join(steps), *net]
        env = dict(os.environ, MARE_HIDDEN_WINDOW="1", SDL_AUDIO_DRIVER="dummy", RECOMP_MENU_BUTTON="guide")
        self.process = subprocess.Popen([str(c) for c in cmd], env=env, cwd=ROOT / "naomi", stdout=subprocess.DEVNULL,
                                        stderr=subprocess.PIPE, text=True, errors="replace")
        self.log = open(home / f"{name}.log", "w")
        threading.Thread(target=self.read, daemon=True).start()

    def read(self):
        for line in self.process.stderr:
            self.said.append((time.monotonic(), line.rstrip()))
            self.log.write(line)
            self.log.flush()

    def when(self, words, limit):
        until = time.monotonic() + limit
        while True:
            for at, line in list(self.said):
                if words in line:
                    return at
            if time.monotonic() > until or (words != LOST and any(LOST in line for _, line in list(self.said))) or (self.process.poll() is not None and time.monotonic() > until - limit + 1):
                return None
            time.sleep(0.02)

    def close(self):
        if self.process.poll() is None:
            self.process.kill()
        self.process.wait()


def left_open(name):
    """The menu open for OPEN seconds or more (a turn of the loop with it open is 16 ms or more)"""
    return ["say:open " + name, "guide", "wait:10", "look", f"wait:{int(OPEN * 1000 / 16)}", "say:close " + name, "guide", "wait:10"]


def match(home, game, roms, host_steps, join_steps):
    port = random.randint(36000, 36999)
    host = Side(home, "host", game, roms, host_steps, ["--host", port])
    time.sleep(0.5)
    return host, Side(home, "join", game, roms, join_steps, ["--join", f"127.0.0.1:{port}"])


def check(roms, game, home):
    fails = []
    # 1. each side's menu, then both, then the other player gone
    host, join = match(home, game, roms, ["frame:120", *left_open("alone"), "frame:360", *left_open("both"), "frame:700", "say:done", "wait:9999"],
                       ["frame:240", *left_open("alone"), "frame:360", *left_open("both"), "frame:700", "say:done", "wait:9999"])
    try:
        for side, name in ((host, "host"), (join, "other player")):
            done = side.when("pad-script: done", 75)
            for which in ("alone", "both"):
                a, b = side.when("pad-script: open " + which, 0), side.when("pad-script: close " + which, 0)
                if a is None or b is None or b - a < OPEN:
                    fails.append(f"{game}: the {name}'s menu ({which}) was not left open: {a}, {b}")
                else:
                    print(f"{game}: the {name}'s menu open {b - a:.1f} s ({which})")
            looks = [line for _, line in side.said if "pad-script: look: " in line]
            if len(looks) != 2 or any("menu closed" in line for line in looks):
                fails.append(f"{game}: the {name}'s menu did not open: {looks}")
            if done is None or any(LOST in line for _, line in side.said):
                fails.append(f"{game}: the match ended on the {name}'s side: {[line for _, line in side.said if line.startswith('online: ')][-2:]}")
        if not fails:
            join.close()
            gone = time.monotonic()
            said = host.when(LOST, 12)
            if said is None:
                fails.append(f"{game}: a player gone was not noticed in 12 seconds")
            else:
                print(f"{game}: a player gone noticed after {said - gone:.1f} s")
    finally:
        for side in (host, join):
            side.close()
    a, b = ([line.split() for line in side.hashes.read_text().splitlines() if len(line.split()) == 2] if side.hashes.exists() else [] for side in (host, join))
    # (a side that was killed: its last lines are not in the file, some 300, and the last there may be cut off)
    a, b = dict(a[:-1]), dict(b[:-1])
    both = a.keys() & b.keys()
    same = sum(a[k] == b[k] for k in both)
    print(f"{game}: {same} of {len(both)} frames both sides logged have the same hash, up to frame {max(map(int, both), default=0)}")
    if same != len(both) or max(map(int, both), default=0) < 600:
        fails.append(f"{game}: the hashes differ, or are too few")
    # 2. the other player gone while this side's menu is open
    host, join = match(home, game, roms, ["frame:120", *left_open("alone"), "wait:9999"], ["wait:9999"])
    try:
        if host.when("pad-script: open alone", 40) is None:
            fails.append(f"{game}: the second match did not begin")
        else:
            time.sleep(0.5)
            join.close()
            closed, said = host.when("pad-script: close alone", 20), host.when(LOST, 12)
            if closed is None or said is None:
                fails.append(f"{game}: a player gone behind an open menu was not noticed")
            else:
                print(f"{game}: a player gone behind an open menu: said {said - closed:+.1f} s from its closing")
    finally:
        for side in (host, join):
            side.close()
    return fails


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return 2
    sys.stdout.reconfigure(line_buffering=True)
    roms, fails = pathlib.Path(sys.argv[1]).resolve(), []
    for game in sys.argv[2:]:
        with tempfile.TemporaryDirectory(prefix="mare-menu-") as folder:
            home = pathlib.Path(os.environ.get("KEEP", folder)) / game
            home.mkdir(parents=True, exist_ok=True)
            fails += check(roms, game, home)
    for fail in fails:
        print("FAIL", fail)
    print("check-online-menu:", "ok" if not fails else f"{len(fails)} failed", f"({' '.join(sys.argv[2:])})")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
