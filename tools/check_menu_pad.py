#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""The in-game menu as a player with only a gamepad goes through it (make check-menu-pad; not in make check: each game
opens a window, hidden, one at a time). A virtual gamepad (frontend/pad_script.h, --pad-script) presses the buttons, so
the events go the whole way, as a real pad's do. In each game:
  1. Start+Back opens the menu; RB goes through every tab and back to the first, LB from it to the last;
  2. Controls, Player 1 controls, the first button after the directions: a press binds the left stick's click, B held
     leaves it so, B pressed binds B, X held leaves it no button, and Usual layout puts back what it had;
  3. Rewind with no gamepad button: the Training page says so (the row and its description); given the left stick's
     click there, the description names it, and held in the game it goes back (game.log: rewind: ... board frame A to
     B, B before A);
  4. Display, Gadgets: its page opens, a gadget is turned on, B goes back;
  5. Display has none of the rows that are on its Shaders and Advanced pages; each of those opens on its own rows and B
     goes back to its row; the SOCD cleaner is on Controls.
Usage: tools/check_menu_pad.py BUILD ZN_ROMS STV_ROMS MODEL2_ROMS NAOMI_ROMS [GAME...]   (sfexp, groovef and vf2 when
none; a NAOMI game's program is naomi/build/<id>/<id>, as naomi's make GAME=<id> builds it)
SHOTS=DIR: the window at each step too, as DIR/<game>-<n>.png."""
import os
import pathlib
import re
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
DISPLAY_LOOKS = 14 # (more than the rows Display has: the last looks are round at the top again)


def naomi(game):
    return not (ROOT / "games" / game).exists() and (ROOT / "naomi" / "games" / game).exists()


def config(game):
    values = {}
    for line in (ROOT / ("naomi/games" if naomi(game) else "games") / game / "game.cfg").read_text().splitlines():
        m = re.match(r"^(\w+)\s*=\s*(.*?)\s*$", line)
        if m:
            values.setdefault(m.group(1), m.group(2))
    return values


def run(build, rom, game, steps, home):
    shots = os.environ.get("SHOTS")
    if shots:
        pathlib.Path(shots).mkdir(parents=True, exist_ok=True)
        numbered, n = [], 0
        for step in steps:
            numbered.append(step)
            if step == "look":
                numbered.append(f"shot:{shots}/{game}-{n:02d}.png")
                n += 1
        steps = numbered
    # (the menu by Guide alone, as the launcher tells every game: a NAOMI program started without it takes the left
    # stick click for the menu too, the button Rewind is given below)
    env = dict(os.environ, MARE_HIDDEN_WINDOW="1", SDL_AUDIO_DRIVER="dummy", RECOMP_MENU_BUTTON="guide")
    # (a NAOMI game's program: naomi/build/<id>/<id>, its sets' folder, at the game's pace always)
    program = ROOT / "naomi" / "build" / game / game if naomi(game) else build / game
    # (NAOMI's software drawing has no Rewind: its GPU's, in the hidden window)
    cmd = [str(program), "--mute", *(["--software", "--real-time"] if not naomi(game) else []), "--settings", str(home / "settings.ini"),
           "--saves", str(home / "saves"), "--roms", str(rom.parent if naomi(game) else rom), "--window-size", "1280x800",
           "--pad-script", ",".join(steps)]
    done = subprocess.run(cmd, env=env, capture_output=True, text=True, timeout=600)
    return done.stdout + done.stderr


def check(build, roms, game):
    cfg = config(game)
    board = cfg.get("board", "zn")
    rom = roms["naomi" if naomi(game) else "stv" if board == "stv" else "model2" if board.startswith("model2") else "kaneko" if board == "kaneko" else "zn"] / f"{game}.zip"
    start = int(cfg.get("title_frame", "1400")) + 100
    rewind_tab = "Game" if naomi(game) else "Training" # (NAOMI's Rewind is on its Game tab)
    open_menu = ["start+back", "wait:20"]
    steps = [f"frame:{start}"] + open_menu + ["look"]
    # 1. the tabs
    steps += ["rightshoulder", "wait:4", "look"] * 12
    steps += ["leftshoulder", "wait:4", "look"]
    # 2. Controls
    steps += ["tab:Controls", "seek:Player 1 controls", "a", "wait:10"] + ["dpdown"] * 4 + ["look"]
    steps += ["a", "wait:4", "look", "leftstick", "wait:6", "look"]
    steps += ["a", "wait:4", "b*80", "wait:6", "look"]
    steps += ["a", "wait:4", "b", "wait:6", "look"]
    steps += ["a", "wait:4", "x*80", "wait:6", "look"]
    steps += ["seek:Usual layout", "a", "wait:6", "look", "SEEK_FIRST", "look"]
    # 3. Rewind
    steps += ["seek:Rewind", "a", "wait:4", "x*80", "wait:6", "look", "b", "wait:6",
              f"tab:{rewind_tab}", "seek:Rewind", "look", "a", "wait:6", "look",
              "tab:Controls", "seek:Player 1 controls", "a", "wait:10", "seek:Rewind", "a", "wait:4", "leftstick", "wait:6", "look",
              "b", "wait:6", f"tab:{rewind_tab}", "seek:Rewind", "look",
              "start+back", "wait:20", "look", "wait:400", "say:rewind", "leftstick*120", "wait:30"]
    # 4. Gadgets
    steps += open_menu + ["tab:Display", "seek:Gadgets", "a", "wait:10", "look", "dpdown", "a", "wait:6", "look", "b", "wait:6", "look"]
    # 5. Shaders, Advanced, the SOCD cleaner (round to the tab again: from its first row)
    steps += ["leftshoulder", "wait:4", "rightshoulder", "wait:4"] + ["dpup", "wait:2"] * 12 + ["dpdown", "wait:4", "look"] * DISPLAY_LOOKS
    steps += ["seek:Shaders", "a", "wait:10", "seek:Shader", "look", "seek:Your own preset", "look", "b", "wait:6", "look"]
    steps += ["seek:Advanced", "a", "wait:10", "seek:VSync", "look", "seek:Overlay text", "look", "seek:Input lag readout", "look", "b", "wait:6", "look"]
    steps += ["tab:Controls", "seek:SOCD cleaner", "look", "tab:Display"]
    steps += ["quit"]

    with tempfile.TemporaryDirectory(prefix="mare-menupad-") as home:
        home = pathlib.Path(home)
        # (the first button's title, for SEEK_FIRST: from a first run up to it)
        first = steps[: steps.index("SEEK_FIRST")]
        out = run(build, rom, game, first[: first.index("a", first.index("seek:Player 1 controls")) + 7] + ["quit"], home)
        looks = [l.split("look: ", 1)[1] for l in out.splitlines() if l.startswith("pad-script: look: ")]
        if not looks:
            return [f"{game}: no menu seen\n{out[-2000:]}"]
        title = re.search(r"row=([^:|]+):", looks[-1])
        if not title:
            return [f"{game}: no action row: {looks[-1]}"]
        title = title.group(1)
        (home / "settings.ini").unlink(missing_ok=True)
        steps = [f"seek:{title}:" if s == "SEEK_FIRST" else s for s in steps]
        out = run(build, rom, game, steps, home)
        ini = (home / "settings.ini").read_text() if (home / "settings.ini").exists() else ""

    looks = [l.split("look: ", 1)[1] for l in out.splitlines() if l.startswith("pad-script: look: ")]
    fails = [f"{game}: {l}" for l in out.splitlines() if l.startswith("pad-script: not found")]

    def field(line, name):
        m = re.search(rf"(?:^| \| ){name}=(.*?)(?: \| \w+=|$)", line)
        return m.group(1) if m else ""

    def expect(i, what, ok):
        if i >= len(looks):
            fails.append(f"{game}: {what}: no look {i} (only {len(looks)})")
        elif not ok(looks[i]):
            fails.append(f"{game}: {what}: {looks[i]}")

    # 1. the tabs: the first again after RB went through them, the last from it with LB
    tabs = [field(l, "tab") for l in looks[:14]]
    if len(tabs) < 14 or tabs[0] not in tabs[1:13]:
        fails.append(f"{game}: RB never came back to {tabs[0] if tabs else '?'}: {tabs}")
    else:
        count = tabs[1:13].index(tabs[0]) + 1
        if len(set(tabs[:count])) != count:
            fails.append(f"{game}: RB went to a tab twice: {tabs[:count + 1]}")
        expect(13, f"LB from the first tab to the last ({tabs[count - 1]})", lambda l: field(l, "tab") == tabs[count - 1] if tabs[12] == tabs[0] else True)
        if tabs[12] != tabs[0]:  # (LB from where RB stopped: the one before)
            expect(13, "LB to the tab before", lambda l: field(l, "tab") == tabs[11])
    # (Game, Display, Controls, Training first, where the game has them; Input latency Game's first row)
    want = [t for t in ("Game", "Display", "Controls", "Training") if t in tabs]
    if tabs[:len(want)] != want:
        fails.append(f"{game}: the tabs begin {tabs[:4]}, not {want}")
    expect(0, "Input latency, Game's first row", lambda l: field(l, "row").startswith("Input latency"))
    # 2. Controls
    at = 14
    usual = field(looks[at], "row") if at < len(looks) else ""
    expect(at, "the first button's row", lambda l: field(l, "page") == "Player 1 controls" and field(l, "row").startswith(title + ":"))
    expect(at + 1, "waiting, the note says hold B and X", lambda l: "Hold B: unchanged" in field(l, "note") and "Hold X: none" in field(l, "note"))
    expect(at + 2, "a press binds the left stick", lambda l: "Left stick click" in field(l, "row"))
    expect(at + 3, "B held: unchanged", lambda l: field(l, "note") == "Unchanged." and "Left stick click" in field(l, "row"))
    expect(at + 4, "B pressed: bound to B", lambda l: "B (right)" in field(l, "row"))
    expect(at + 5, "X held: no button", lambda l: field(l, "row").rstrip(" =").endswith("no button"))
    expect(at + 6, "Usual layout", lambda l: "back as they first were" in field(l, "note"))
    expect(at + 7, "Usual layout: the button it first had", lambda l: field(l, "row") == usual)
    # 3. Rewind
    at += 8
    expect(at, "Rewind cleared", lambda l: field(l, "row").startswith("Rewind") and "no button" in field(l, "row"))
    expect(at + 1, "Training: Rewind's row", lambda l: field(l, "tab") == rewind_tab and field(l, "row").startswith("Rewind"))
    expect(at + 2, "Rewind on with no button: said", lambda l: "No button set" in field(l, "note") and "No button set" in field(l, "about"))
    expect(at + 3, "Rewind given the left stick", lambda l: "Left stick click" in field(l, "row"))
    expect(at + 4, "Rewind's description names it", lambda l: "Left stick click" in field(l, "about") and "No button set" not in field(l, "about"))
    expect(at + 5, "the menu closed", lambda l: l == "menu closed")
    went = re.search(r"rewind: ([\d.]+) s back, board frame (\d+) to (\d+)", out)
    if not went or not int(went.group(3)) < int(went.group(2)) or float(went.group(1)) <= 0:
        fails.append(f"{game}: no rewind in the game: {went.group(0) if went else 'no rewind line'}")
    # 4. Gadgets
    at += 6
    expect(at, "the Gadgets page", lambda l: field(l, "page") == "Gadgets")
    expect(at + 1, "a gadget turned on", lambda l: field(l, "page") == "Gadgets" and field(l, "row").endswith("= On"))
    expect(at + 2, "B: back from Gadgets", lambda l: field(l, "page") != "Gadgets")
    # 5. Shaders, Advanced, the SOCD cleaner
    at += 3
    shown = [field(l, "row").split(" = ")[0].rstrip(" >") for l in looks[at:at + DISPLAY_LOOKS] if field(l, "tab") == "Display" and field(l, "row")]
    for row in ("Shaders", "Advanced", "Gadgets", "Scaling", "FPS counter"):
        if not any(s.startswith(row) for s in shown):
            fails.append(f"{game}: Display has no {row}: {shown}")
    order = list(dict.fromkeys(shown))
    scaling = next((i for i, s in enumerate(order) if s.startswith("Scaling")), -1)
    if scaling < 0 or not "".join(order[scaling + 1:scaling + 2]).startswith("Shaders"):
        fails.append(f"{game}: Shaders does not follow Scaling: {order}")
    for row in ("Shader", "Your own preset", "Scanline direction", "Shader settings", "VSync", "Black frame insertion", "Flicker blend",
                "Overlay opacity", "Overlay text", "Overlay font", "Input lag readout", "Arcade monitor"):
        if any(re.match(re.escape(row) + r"(?!\w)", s) for s in shown):
            fails.append(f"{game}: {row} is still on Display: {shown}")
    at += DISPLAY_LOOKS
    for page, rows in (("Shaders", ("Shader", "Your own preset")), ("Advanced", ("VSync", "Overlay text", "Input lag readout"))):
        for row in rows:
            expect(at, f"{page}: {row}", lambda l, page=page, row=row: field(l, "page") == page and field(l, "row").startswith(row))
            at += 1
        expect(at, f"B: back on {page}'s row", lambda l, page=page: field(l, "page") != page and field(l, "row").startswith(page))
        at += 1
    expect(at, "Controls: SOCD cleaner", lambda l: field(l, "tab") == "Controls" and field(l, "row").startswith("SOCD cleaner"))
    if "rewind=" not in ini:
        fails.append(f"{game}: settings.ini has no rewind binding")
    if fails and os.environ.get("LOOKS"):  # (LOOKS=1: every look line, to see where it went)
        for i, l in enumerate(looks):
            print(f"  {i:2d} {l[:180]}")
        print("\n".join("  " + l for l in out.splitlines() if l.startswith(("pad-script", "rewind"))))
    print(f"{game}: {len(looks)} looks, tabs {tabs[:tabs[1:13].index(tabs[0]) + 1] if tabs and tabs[0] in tabs[1:13] else tabs}; "
          f"{went.group(0) if went else 'no rewind'}")
    return fails


def main():
    if len(sys.argv) < 6:
        print(__doc__)
        return 2
    build = pathlib.Path(sys.argv[1]).resolve()
    roms = {"zn": pathlib.Path(sys.argv[2]).resolve(), "stv": pathlib.Path(sys.argv[3]).resolve(), "model2": pathlib.Path(sys.argv[4]).resolve(),
            "naomi": pathlib.Path(sys.argv[5]).resolve(), "kaneko": pathlib.Path(os.environ.get("KANEKO_ROMS", "../kaneko-roms")).resolve()}
    games = sys.argv[6:] or ["sfexp", "groovef", "vf2"]
    fails = []
    for game in games:
        fails += check(build, roms, game)
    for f in fails:
        print("FAIL", f)
    print("check-menu-pad:", "ok" if not fails else f"{len(fails)} failed", f"({' '.join(games)})")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
