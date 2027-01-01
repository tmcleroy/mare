#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""What a frame costs in play with the lag options, and whether the late ones are those where the controls changed.

    tools/lag_play.py ROMS GAME...        (from naomi/, after `make GAME=<id>`; build/<id>/<id>, or --programs FOLDER)
      --ways plain,less,once,onceahead    which (these)
      --seconds 60                        of play measured in each way
      --out FOLDER                        logs, pictures and results (work/lag-play); a result there already is not run again
      --wrap "COMMAND"                    before the program: "gamescope --backend headless -W 3840 -H 2160 --"
      --hidden                            the program's own hidden window instead (a Mac)
      --size WxH                          the window (3840x2160)
      --also NAME=N,...                   more features on in every way (side_art=3)
      --moments-from FOLDER               the moments another run saved (its --out)
      --moments                           only the moments of play and their pictures
      --stop-if REGEX                     stop when a program whose path matches runs (a game the player opened; Linux)

Every way begins from the same saved moment of play, with the same presses, Rewind and the input lag readout on, at 4x: plain (no lag option),
less (One frame less, Newest controls), once (Draw at once, Newest controls), onceahead (that and Run-ahead 1). A game without an option has the
rest of it, and Run-ahead stops by itself where the game has no more lag to hide ("ran ahead"). Late: the port's own work in a frame, without its waits for the display, is longer than one of the board's (MARE_PART_LOG)."""
import argparse, json, os, re, shlex, shutil, signal, subprocess, sys, time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FRAME = 1000 / 59.94
START, UP, DOWN, LEFT, RIGHT, A, B, C = 0x8000, 0x2000, 0x1000, 0x0800, 0x0400, 0x0200, 0x0100, 0x0080
OFF = "free_play=1,run_ahead=0,early_frame=0,one_frame_less=0,draw_at_once=0,newest_controls=0,rewind=1,input_lag=1"
WAYS = {"plain": OFF, "less": OFF + ",one_frame_less=1,newest_controls=1", "once": OFF + ",draw_at_once=1,newest_controls=1",
        "onceahead": OFF + ",draw_at_once=1,newest_controls=1,run_ahead=2"}  # (run_ahead: Off, Auto, 1 frame, ...)
PARTS = ("board", "larger", "ahead", "sooner", "readout", "rewind")
MORE = ("kept", "aheadrun", "soonerrun", "picture", "putback")
# How each gets into play: presses (frame, frames, buttons), more features, the frame the moment is saved at
WAYIN = {"undefeat": ([(1400, 10, START), (1500, 10, A), (1600, 10, A)], "", 2700),
         "ikaruga": ([(1000, 8, START), (1400, 10, START), (1700, 10, START), (1900, 10, START)], "", 3000),
         "trizeal": ([(540, 8, START), (640, 6, START)], ",straight_to_title=1", 1500),
         "cvs2": ([(1900, 8, START), *((f, 6, A) for f in range(2100, 4200, 60))], "", 4800),
         "mvsc2": ([(2450, 10, START), *((f, 6, A) for f in range(2600, 4300, 90))], "", 5000),
         "doa2m": ([(4900, 10, START), (5200, 10, START), *((f, 6, A) for f in range(5400, 7000, 90))], "", 7800)}


def presses(first, last):
    """Player 1's, always the same: a direction, a button, both, a change every 12 to 28 frames and at each release; Start now and then"""
    moves = (RIGHT, RIGHT | A, LEFT | A, A, UP, DOWN | A, LEFT | B, DOWN, UP | A, LEFT)
    out, at, i = [], first, 0
    while at < last:
        out += ["--press", f"{at}:{4 + i * 7 % 19}:{moves[i * 3 % 10]:04x}"]
        at, i = at + 12 + i * 11 % 17, i + 1
    for at in range(first, last, 211):
        out += ["--press", f"{at}:6:{START:04x}"]  # (a continue)
    return out


def opened(regex):
    if not regex:
        return False
    for p in Path("/proc").glob("[0-9]*/exe"):
        try:
            if re.search(regex, os.readlink(p)):
                return True
        except OSError:
            pass
    return False


def run(a, game, folder, features, frames, more, unpaced=False, env=None):
    if opened(a.stop_if):
        sys.exit("the player opened a game: stopped, the rest another time")
    folder.mkdir(parents=True, exist_ok=True)
    args = [*shlex.split(a.wrap), str((a.programs or ROOT / "build" / game) / game), "--game", f"games/{game}/game.cfg", "--roms", str(a.roms), "--mute",
            "--settings", str(folder / "s.ini"), "--saves", str(folder / "saves"), "--window-size", a.size, "--features", features, "--scale", "4",
            "--frames", str(frames), *more, *(["--unpaced"] if unpaced else [])]
    its = dict(os.environ, SDL_AUDIO_DRIVER="dummy", SDL_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT="0x0001/0x0001", NAOMICOMP_KEEP_CHOICES="1", **(env or {}))
    if a.hidden:
        its["MARE_HIDDEN_WINDOW"] = "1"
    limit = time.time() + frames / 60 * 4 + 90
    with open(folder / "log", "w") as log:
        p = subprocess.Popen(args, cwd=ROOT, env=its, stdout=log, stderr=subprocess.STDOUT, start_new_session=True)
        try:
            while p.poll() is None:
                time.sleep(0.5)
                if opened(a.stop_if):
                    sys.exit("the player opened a game: stopped, the rest another time")
                if time.time() > limit:
                    raise RuntimeError(f"{game}: still running long after its time")
        finally:
            if p.poll() is None:
                os.killpg(p.pid, signal.SIGTERM)
                p.wait()
    said = (folder / "log").read_text(errors="replace")
    if p.returncode:
        raise RuntimeError(f"{game}: stopped with {p.returncode}: {said[-300:]}")
    return said


def moment(a, game):
    folder = (a.moments_from or a.out) / game / "moment"
    state = folder / "state"
    if not state.exists():
        shutil.rmtree(folder, ignore_errors=True)
        ways, features, at = WAYIN[game]
        press = [x for f, n, bits in ways for x in ("--press", f"{f}:{n}:{bits:04x}")]
        run(a, game, folder, OFF + features, at + 30, [*press, "--state-out", f"{at}:{state}", "--window-shot", f"{at + 10}:{folder / 'moment.png'}"], unpaced=True)
        if not state.exists():
            raise RuntimeError(f"{game}: no state saved")
    return state


def middle(rows, i):
    return sorted(r[i] for r in rows)[len(rows) // 2] if rows else 0.0


def summary(rows):
    """Frame rows (number, changed, taken, board frames, ms, parts, more)"""
    ms = sorted(r[4] for r in rows)
    n = len(ms)
    one = {"frames": n, "late": sum(m > FRAME for m in ms), "median": ms[n // 2], "p95": ms[min(n - 1, n * 95 // 100)], "most": ms[-1]} if n else {"frames": 0, "late": 0}
    one["ran_ahead"] = sum(r[7] > 0.5 for r in rows)
    one["runs"] = round(sum(r[3] for r in rows) / n, 2) if n else 0
    one.update({name: middle(rows, 5 + i) for i, name in enumerate(PARTS + MORE)})
    one["rest"] = round(sorted(r[4] - sum(r[5:5 + len(PARTS)]) for r in rows)[n // 2], 2) if n else 0
    return one


def play(a, game, way):
    state = moment(a, game)
    folder = a.out / game / way
    shutil.rmtree(folder, ignore_errors=True)
    first, last = 10, 70 + a.seconds * 60
    said = run(a, game, folder, WAYS[way] + (f",{a.also}" if a.also else ""), last, ["--state-in", str(state), *presses(first, last), "--window-shot", f"60:{folder / 'start.png'}", "--window-shot",
               f"{last - 5}:{folder / 'end.png'}"], env={"MARE_PART_LOG": str(folder / "parts")})
    rows = [[float(x) for x in line.split()] for line in (folder / "parts").read_text().splitlines()]
    # (a picture's writing to a file is no frame's work)
    rows = [r for r in rows if len(r) == 5 + len(PARTS) + len(MORE) and 100 <= r[0] < last - 8]
    if not rows:
        raise RuntimeError(f"{game} {way}: no frames logged: {said[-300:]}")
    late = [r for r in rows if r[4] > FRAME]
    return {"game": game, "way": way, "all": summary(rows), "changed": summary([r for r in rows if r[1]]), "others": summary([r for r in rows if not r[1]]), "late": summary(late),
            "longest": [[int(r[0]), int(r[1]), *r[3:]] for r in sorted(rows, key=lambda r: -r[4])[:10]], "options": re.findall(r"^options: (.*)$", said, re.M)[-1:], "ahead": re.findall(r"^run-ahead: .*$", said, re.M)}


def table(found):
    lines = ["| Game | Way | median | p95 | worst | late | ran ahead | where controls changed: frames | late | ms | the others: late | ms |", "| --- | --- |" + " ---: |" * 10]
    for r in found:
        t, c, o = r["all"], r["changed"], r["others"]
        lines.append(f"| {r['game']} | {r['way']} | {t['median']:.1f} | {t['p95']:.1f} | {t['most']:.1f} | {t['late']} of {t['frames']} | {100 * t['ran_ahead'] // max(1, t['frames'])} % | {c['frames']} | {c['late']} | "
                     f"{c.get('median', 0):.1f} | {o['late']} | {o.get('median', 0):.1f} |")
    lines += ["", "Middle figures, ms (runs: the board's frames run for one):", "",
              "| Game | Way | frames | runs | " + " | ".join(PARTS + ("rest",)) + " | of them: " + " | ".join(MORE) + " |", "| --- | --- | --- |" + " ---: |" * (2 + len(PARTS) + len(MORE))]
    for r in found:
        for which in ("changed", "others", "late"):
            s = r[which]
            if s["frames"]:
                lines.append(f"| {r['game']} | {r['way']} | {which} ({s['frames']}) | {s['runs']} | " + " | ".join(f"{s[k]:.1f}" for k in PARTS + ("rest",) + MORE) + " |")
    return "\n".join(lines)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("roms", type=lambda s: Path(s).resolve())
    p.add_argument("games", nargs="+", choices=list(WAYIN))
    p.add_argument("--ways", default=",".join(WAYS))
    p.add_argument("--seconds", type=int, default=60)
    p.add_argument("--out", type=lambda s: Path(s).resolve(), default=ROOT / "work/lag-play")
    p.add_argument("--programs", type=lambda s: Path(s).resolve())
    p.add_argument("--wrap", default="")
    p.add_argument("--hidden", action="store_true")
    p.add_argument("--size", default="3840x2160")
    p.add_argument("--moments", action="store_true")
    p.add_argument("--stop-if", default="")
    p.add_argument("--also", default="")
    p.add_argument("--moments-from", type=lambda s: Path(s).resolve())
    a = p.parse_args()
    found, bad = [], 0
    for game in a.games:
        if a.moments:
            moment(a, game)
            continue
        for way in a.ways.split(","):
            kept = a.out / game / f"{way}.json"
            try:
                if not kept.exists():
                    kept.parent.mkdir(parents=True, exist_ok=True)
                    kept.write_text(json.dumps(play(a, game, way)))
                found.append(json.loads(kept.read_text()))
                t = found[-1]["all"]
                print(f"{game} {way}: {t['median']:.1f} median, {t['p95']:.1f} p95, {t['late']} of {t['frames']} late", flush=True)
            except RuntimeError as why:
                bad += 1
                print(f"FAILED: {why}", flush=True)
    if found:
        print("\n" + table(found))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
