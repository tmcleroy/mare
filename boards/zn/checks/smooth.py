#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""How smoothly each game plays on this machine: every game from the same moment of play, with the same presses, at its own speed, in a window.

    boards/zn/checks/smooth.py PROGRAMS ROMS [GAME...]      (no GAME: every ZN, G-Net and Namco game)
      --ways plain,ahead,fighter4x,fighterahead4x,all,all4x,rewind   which (these, by default); a way's name with +aids: Rewind and the input lag readout on too
      --seconds 60     of play measured in each way
      --out FOLDER     what was found, a file a way, and the pictures (work/smooth); what is there already is not run again
      --wrap "COMMAND" put before the program: "gamescope --backend headless -W 1920 -H 1080 --" for a real window nobody sees
      --hidden         the program's own hidden window instead (a Mac)
      --stop-if REGEX  stop when a program whose command line matches is running that was not started here (a game the player opened)
      --early-presses  every press known as soon as the frame before it is done. Else each comes at some moment of that time, as a player's does
      --table          only the table of what is in FOLDER

The ways: no lag option; Run-ahead 1; every lag option the player can combine (Run-ahead 1, One frame less, Draw at once, Newest controls; those the
game has); the same at Internal resolution 4x. fighter4x is One frame less and Newest controls at 4x, fighterahead4x that and Run-ahead 1. Early frame is experimental and needs a choice of its own: --ways early adds it to `all`.
The rewind way holds Rewind for four seconds twice, with the options of `all`, and says how far it went, the time from picture to picture
meanwhile, and, in a second run as fast as the machine goes, whether each frame played after it is the one played there before.

A game's moment is saved once (a slot's file) and every way begins from it: in a fighting game its first fight, else some seconds after
Start. The pictures at the start and end of each way are kept, to see that it was play.
A frame's time is the port's own work, without its waits for the display: MARE_FRAME_LOG's; what it went to is the log's host lines', and
MARE_PART_LOG's for the frames where the controls changed: those have to be run again when they were run ahead."""
import argparse, json, os, re, shlex, shutil, signal, subprocess, sys, time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tools"))
from perf_table import LINE, PARTS  # noqa: E402

BOARDS = ("zn1", "zn2", "system11", "system12")
OFF = "-run_ahead,-early_frame,-one_frame_less,-draw_at_once,-newest_controls,-rewind,-input_lag,internal_resolution=off"
ALL = OFF + ",run_ahead=1,one_frame_less=1,draw_at_once=1,newest_controls=1"
WAYS = {"plain": OFF, "ahead": OFF + ",run_ahead=1", "all": ALL, "all4x": ALL + ",internal_resolution=4x", "early": ALL + ",early_frame=1",
        "fighter4x": OFF + ",one_frame_less=1,newest_controls=1,internal_resolution=4x", "fighterahead4x": OFF + ",run_ahead=1,one_frame_less=1,newest_controls=1,internal_resolution=4x",
        "rewind": ALL + ",rewind=1"}
WAYS.update({way + "+aids": features + ",rewind=1,input_lag=1" for way, features in list(WAYS.items()) if way != "rewind"})
USUAL = ("plain", "ahead", "fighter4x", "fighterahead4x", "all", "all4x", "rewind")
START, COIN, SETTLE, HOLD, QUIET = 0x10, 0x4, 60, 240, 1000
# (frames from the coin to play, where the usual is not it: looked at in the pictures)
LATER = {}


def config(game):
    return dict(re.findall(r"^(\w+) = (.*)$", (ROOT / "games" / game / "game.cfg").read_text(), re.M))


def rewind_bit():
    text = (ROOT / "frontend/bindings.h").read_text()
    return eval(re.search(r"kRewindBit = (0x[0-9A-Fa-f]+|1u? << \d+)", text)[1].replace("u", ""))


def presses(first, last):
    """Player 1's from `first` on, always the same: a direction, a button, both; Start now and then, for a continue"""
    out, i, at = [], 0, first
    moves = (0x10, 0x11, 0x14, 0x18, 0x20, 0x02, 0x48, 0x04, 0x28, 0x01)
    while at < last:
        out += ["--press", f"{at}:{4 + i * 7 % 19}:{moves[i * 3 % 10]:#x}"]
        at, i = at + 12 + i * 11 % 17, i + 1
    for at in range(first, last, 211):
        out += ["--system", f"{at}:6:{START:#x}"]
    return out


class Stopped(Exception):
    pass


class Runner:
    def __init__(self, args):
        self.a = args
        self.env = dict(os.environ, MARE_CLOCK="1798000000", MARE_TOOL_TIMES="1", SDL_AUDIODRIVER="dummy", SDL_JOYSTICK_HIDAPI="0", SDL_JOYSTICK_MFI="0",
                        SDL_JOYSTICK_IOKIT="0", SDL_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT="0x0001/0x0001")
        if not args.early_presses:
            self.env["MARE_PRESS_SPREAD"] = "1"
        if args.wrap:
            for name in ("SDL_VIDEODRIVER", "DISPLAY", "WAYLAND_DISPLAY"):
                self.env.pop(name, None)
        if args.hidden:
            self.env["MARE_HIDDEN_WINDOW"] = "1"

    def opened(self):
        """A program the player opened (ours have --settings under the folder)"""
        if not self.a.stop_if:
            return None
        listed = subprocess.run(["ps", "-axo", "args="], capture_output=True, text=True, errors="replace").stdout.splitlines()
        mine = str(self.a.out)
        return next((line for line in listed if re.search(self.a.stop_if, line) and mine not in line and "smooth.py" not in line), None)

    def run(self, game, folder, features, frames, more, window=True, real=True, env=None):
        if line := self.opened():
            raise Stopped(line[:120])
        folder.mkdir(parents=True, exist_ok=True)
        args = [str(self.a.programs / game), "--roms", str(self.a.roms), "--mute", "--saves", str(folder), "--settings", str(folder / "s.ini"), "--frames", str(frames),
                "--features", "free_play=1," + features, *more]
        its = dict(self.env, MARE_HOME=str(folder), **(env or {}))
        if real:
            args.append("--real-time")
        if window:
            args = shlex.split(self.a.wrap) + args
        else:
            args.append("--software")
            its["SDL_VIDEODRIVER"] = "dummy"
        limit = time.time() + (frames / 60 * 3 if real else 600) + 120
        with open(folder / "log", "w") as log:
            p = subprocess.Popen(args, env=its, stdout=log, stderr=subprocess.STDOUT, start_new_session=True)
            try:
                while True:
                    try:
                        p.wait(1)
                        break
                    except subprocess.TimeoutExpired:
                        pass
                    if line := self.opened():
                        raise Stopped(line[:120])
                    if time.time() > limit:
                        raise RuntimeError("still running long after its time: stopped")
            finally:
                if p.poll() is None:
                    os.killpg(p.pid, signal.SIGTERM)  # (its own session: it and its wrapper, nothing else)
                    try:
                        p.wait(5)
                    except subprocess.TimeoutExpired:
                        os.killpg(p.pid, signal.SIGKILL)
                        p.wait()
        said = (folder / "log").read_text(errors="replace")
        if p.returncode:
            raise RuntimeError(f"stopped with {p.returncode}: {said[-400:]}")
        return said

    # ---- The moment every way begins from
    def moment(self, game):
        folder = self.a.out / game / "moment"
        note = folder / "moment.json"
        if note.exists():
            return json.loads(note.read_text())
        shutil.rmtree(folder, ignore_errors=True)
        coin = int(config(game).get("check_coin", 900))
        last = coin + 4500
        way = ["--system", f"{coin - 40}:6:{COIN:#x}", "--system", f"{coin}:6:{COIN:#x}", *presses(coin + 40, last)]
        at, fight = coin + LATER.get(game, 1500), False
        if game not in LATER:
            # (a fighting game's: the first fight that has been on for a second)
            self.run(game, folder / "look", OFF, last, way, window=False, real=False, env={"MARE_FRAME_LOG": str(folder / "look.frames")})
            on = 0
            for line in (folder / "look.frames").read_text().splitlines():
                cells = line.split()
                on = on + 1 if cells[-1] == "1" else 0
                if on == 60:
                    at, fight = int(cells[0]), True
                    break
            shutil.rmtree(folder / "look")
        said = self.run(game, folder, OFF, at + 90, [*way, "--save-slot", str(at), "--shot", f"{at}:{folder / 'moment.png'}"], window=False, real=False)
        found = re.search(r"state: slot \d+ saved at frame (\d+) \((\w+)\)", said)
        if not found:
            raise RuntimeError("no state saved: " + said[-300:])
        got = {"game": game, "at": at, "fight": fight, "state": found[2]}
        note.write_text(json.dumps(got))
        return got

    def begin(self, game, way, moment):
        """A folder with the moment's slot in it, and the arguments that load it"""
        folder = self.a.out / game / way
        shutil.rmtree(folder, ignore_errors=True)
        shutil.copytree(self.a.out / game / "moment", folder, ignore=shutil.ignore_patterns("s.ini*", "log", "logs", "*.png", "*.json", "look*", "replays"))
        return folder, ["--load-slot", "5"]

    # ---- A way, and what it came to
    def play(self, game, way):
        moment = self.moment(game)
        folder, load = self.begin(game, way, moment)
        first, last = 10, SETTLE + 10 + self.a.seconds * 60
        said = self.run(game, folder, WAYS[way], last, [*load, *presses(first, last), "--shot", f"{SETTLE}:{folder / 'start.png'}", "--shot", f"{last - 5}:{folder / 'end.png'}"],
                        env={"MARE_FRAME_LOG": str(folder / "frames"), "MARE_PART_LOG": str(folder / "parts")})
        self.loaded(said, moment)
        return {**moment, "way": way, **self.sums(folder / "frames", said, first + SETTLE, last)}

    def loaded(self, said, moment):
        found = re.search(r"state: slot \d+ loaded, the board at frame \d+ \((\w+)\)", said)
        if not found or found[1] != moment["state"]:
            raise RuntimeError(f"the moment did not load as it was saved ({found and found[1]}, {moment['state']})")

    def sums(self, path, said, first, last):
        rows = [line.split() for line in path.read_text().splitlines()]
        rows = [r for r in rows if len(r) > 11 and first <= int(r[0]) < last]
        if not rows:
            raise RuntimeError("no frames logged")
        work = [float(r[2]) - float(r[-8]) for r in rows]
        cpu = [float(r[-9]) for r in rows]
        lines = [LINE.match(line) for line in said.splitlines() if line.startswith("host: ") and LINE.match(line)]
        frame = float(lines[0][5]) if lines else 16.7
        counted = sum(int(l[1]) for l in lines) or 1
        parts = {part: round(sum(int(l[1]) * float(l[9 + i] or 0) for l in lines) / counted, 2) for i, part in enumerate(PARTS)}
        order = sorted(work)
        n = len(work)
        changed = self.changed(path.with_name("parts"), {int(r[0]): w for r, w in zip(rows, work)}, frame)
        longest = sorted(range(n), key=lambda i: -work[i])[:12]
        options = [line[9:] for line in said.splitlines() if line.startswith("options: ")]
        return {"frames": n, "frame": frame, "median": order[n // 2], "p95": order[min(n - 1, n * 95 // 100)], "most": order[-1],
                "over": sum(w > frame for w in work), "parts": parts, "fighting": round(sum(r[-1] == "1" for r in rows) / n, 2),
                "changed": sum(r[1] == "1" for r in rows), "changed_over": sum(w > frame and r[1] == "1" for w, r in zip(work, rows)),
                "at_change": changed, "longest": [[int(rows[i][0]), round(work[i], 1), round(cpu[i], 1)] for i in longest],
                "options": options[-1] if options else "?", "options_seen": len(set(options))}

    @staticmethod
    def changed(path, work, frame):
        """What the frames where the controls changed were made of, beside the others: the middle one of each figure"""
        if not path.exists():
            return None
        rows = {int(r[0]): [float(x) for x in r[1:]] for r in (line.split() for line in path.read_text().splitlines()) if len(r) == 6 + len(PARTS) - 1}
        out = {}
        for name, want in (("changed", 1), ("others", 0)):
            of = [f for f in work if f in rows and rows[f][0] == want]
            if of:
                middle = lambda i: sorted(rows[f][i] for f in of)[len(of) // 2]
                out[name] = {"frames": len(of), "over": sum(work[f] > frame for f in of), "ms": round(sorted(work[f] for f in of)[len(of) // 2], 1),
                             "again": sum(rows[f][1] == 0 for f in of), "boards": round(sum(rows[f][2] for f in of) / len(of), 2), "past": middle(4),
                             **{part: middle(5 + i) for i, part in enumerate(PARTS[:-1])}}
        return out

    def rewind(self, game):
        """Two holds, the first after play with nothing pressed (what is played again is the same then), the second in the middle of presses"""
        moment = self.moment(game)
        bit = rewind_bit()
        quiet = 610
        hold = quiet + QUIET
        again = hold + HOLD + QUIET  # (nothing pressed until it is past where it was)
        second = again + 900
        last = second + HOLD + 300
        hand = [*presses(10, quiet), *presses(again, second), *presses(second + HOLD, last), "--press", f"{hold}:{HOLD}:{bit:#x}", "--press", f"{second}:{HOLD}:{bit:#x}"]
        folder, load = self.begin(game, "rewind", moment)
        said = self.run(game, folder, WAYS["rewind"], last, [*load, *hand, "--shot", f"{hold - 5}:{folder / 'before.png'}", "--shot", f"{hold + HOLD + 5}:{folder / 'after.png'}"],
                        env={"MARE_FRAME_LOG": str(folder / "frames")})
        self.loaded(said, moment)
        went = [[float(s), int(a), int(b)] for s, a, b in re.findall(r"rewind: ([\d.]+) s back, board frame (\d+) to (\d+)", said)]
        when = {int(r[0]): (float(r[-2]), float(r[2]) - float(r[-8])) for r in (line.split() for line in (folder / "frames").read_text().splitlines()) if len(r) > 11}
        # (from a pass's end to the next one's: what the player sees as smooth)
        # (every other pass goes back a moment and has the work of it, so two passes together, halved: else their work's difference counts as unevenness)
        gaps = [(when[f][0] - when[f - 2][0]) / 2 for from_ in (hold, second) for f in range(from_ + 4, from_ + HOLD) if f in when and f - 2 in when]
        work = [when[f][1] for from_ in (hold, second) for f in range(from_ + 1, from_ + HOLD) if f in when]
        first_back = [round(when[f + HOLD][1], 1) for f in (hold, second) if f + HOLD in when]
        play = self.sums(folder / "frames", said, 10 + SETTLE, hold)
        # (the same as fast as it goes, with every state's hash)
        step, load = self.begin(game, "rewind-step", moment)
        said = self.run(game, step, WAYS["rewind"], last, [*load, *hand, "--state-log", str(step / "states")], window=False, real=False)
        was, same, wrong, back, before = {}, 0, [], 0, None
        for line in (step / "states").read_text().splitlines():
            f, h = line.split()
            f = int(f)
            back += before is not None and f <= before
            # (after the first hold only: the presses after the second are not those there before it)
            if back == 1 and f in was:
                same += was[f] == h
                if was[f] != h:
                    wrong.append(f)
            was[f] = h
            before = f
        (step / "states").unlink()
        far = [[float(s), int(a), int(b)] for s, a, b in re.findall(r"rewind: ([\d.]+) s back, board frame (\d+) to (\d+)", said)]
        order = sorted(gaps) or [0]
        return {**moment, "way": "rewind", "went": went, "went_step": far, "gap_median": round(order[len(order) // 2], 1), "gap_p95": round(order[len(order) * 95 // 100], 1),
                "gap_most": round(order[-1], 1), "gaps_long": sum(g > 1.5 * play["frame"] for g in gaps), "gaps": len(gaps), "work_most": round(max(work, default=0), 1),
                "first_after": first_back, "same": same, "wrong": len(wrong), "first_wrong": wrong[:1], "play": play}


def table(out):
    found = [json.loads(p.read_text()) for p in sorted(out.glob("*/*.result.json"))]
    plays = [r for r in found if r["way"] != "rewind" and "failed" not in r]
    lines = ["| Game | Way | median | p95 | worst | over | board | larger | ahead | sooner | rest |", "| --- | --- |" + " ---: |" * 9]
    order = {w: i for i, w in enumerate(WAYS)}
    worst = {}
    for r in plays:
        worst[r["game"]] = max(worst.get(r["game"], 0), r["over"] / r["frames"])
    for r in sorted(plays, key=lambda r: (-worst[r["game"]], r["game"], order[r["way"]])):
        p = r["parts"]
        lines.append(f"| {r['game']} | {r['way']} | {r['median']:.1f} | {r['p95']:.1f} | {r['most']:.1f} | {r['over']} of {r['frames']} | {p['board']:.1f} | {p['larger']:.1f} | "
                     f"{p['ahead']:.1f} | {p['sooner']:.1f} | {p['readout'] + p['rewind'] + p['rest']:.1f} |")
    lines += ["", "Where the controls changed (middle figures; runs: the board's frames run for one, those in the wait before it too; past: an early run's time past the wait):", "",
              "| Game | Way | frames | late | ms | runs | past | board | larger | ahead | sooner | readout | the others: ms | late |", "| --- | --- |" + " ---: |" * 12]
    for r in sorted(plays, key=lambda r: (r["game"], order[r["way"]])):
        c, o = ((r.get("at_change") or {}).get(k) for k in ("changed", "others"))
        if c and o:
            lines.append(f"| {r['game']} | {r['way']} | {c['frames']} | {c['over']} | {c['ms']} | {c['boards']} | {c['past']:.1f} | {c['board']:.1f} | {c['larger']:.1f} | {c['ahead']:.1f} | {c['sooner']:.1f} | "
                         f"{c['readout']:.1f} | {o['ms']} | {o['over']} |")
    lines += ["", "| Game | Rewind went back (s) | picture to picture, median | p95 | worst | long ones | played on, the same | not |", "| --- | --- |" + " ---: |" * 6]
    for r in found:
        if r["way"] == "rewind" and "failed" not in r:
            lines.append(f"| {r['game']} | {', '.join(str(w[0]) for w in r['went']) or 'none'} | {r['gap_median']} | {r['gap_p95']} | {r['gap_most']} | {r['gaps_long']} of {r['gaps']} | {r['same']} | "
                         f"{r['wrong']}{' from ' + str(r['first_wrong'][0]) if r['first_wrong'] else ''} |")
    lines += [""] + [f"FAILED {r['game']} {r['way']}: {r['failed']}" for r in found if "failed" in r]
    return "\n".join(lines)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("programs", type=lambda s: Path(s).resolve())
    p.add_argument("roms", type=lambda s: Path(s).resolve())
    p.add_argument("games", nargs="*")
    p.add_argument("--ways", default=",".join(USUAL))
    p.add_argument("--seconds", type=int, default=60)
    p.add_argument("--out", type=lambda s: Path(s).resolve(), default=ROOT / "work/smooth")
    p.add_argument("--wrap", default="")
    p.add_argument("--hidden", action="store_true")
    p.add_argument("--early-presses", action="store_true")
    p.add_argument("--stop-if", default="")
    p.add_argument("--table", action="store_true")
    a = p.parse_args()
    ways = a.ways.split(",")
    if unknown := [w for w in ways if w not in WAYS]:
        sys.exit(f"no such way: {unknown}")
    if a.table:
        print(table(a.out))
        return 0
    games = a.games or [g for g in sorted(f.parent.name for f in (ROOT / "games").glob("*/game.cfg")) if config(g).get("board") in BOARDS]
    runner = Runner(a)
    bad = 0
    for game in games:
        for way in ways:
            result = a.out / game / f"{way}.result.json"
            if result.exists() and "failed" not in json.loads(result.read_text()):
                continue
            try:
                got = runner.rewind(game) if way == "rewind" else runner.play(game, way)
            except Stopped as why:
                print(f"the player opened something: stopped, the rest another time ({why})", flush=True)
                return 2
            except (RuntimeError, OSError) as why:
                got = {"game": game, "way": way, "failed": str(why)}
                bad += 1
            result.parent.mkdir(parents=True, exist_ok=True)
            result.write_text(json.dumps(got))
            if "failed" in got:
                print(f"{game} {way}: FAILED: {got['failed']}", flush=True)
            elif way == "rewind":
                print(f"{game} rewind: back {got['went']}, picture to picture {got['gap_median']} median, {got['gap_most']} worst, {got['gaps_long']} long; then {got['same']} frames as before, {got['wrong']} not", flush=True)
            else:
                print(f"{game} {way}: {got['median']:.1f} median, {got['p95']:.1f} p95, {got['most']:.1f} worst, {got['over']} of {got['frames']} over {got['frame']}; {got['parts']}", flush=True)
    print("\n" + table(a.out))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
