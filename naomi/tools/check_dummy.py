#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
#
# The training dummy, played through in a headless training session (runtime/dummy.h's NAOMICOMP_DUMMY_LOG):
#   python3 tools/check_dummy.py GAME HEADLESS ROMS OUT
#   python3 tools/check_dummy.py --self-test      (its judging of a replay, on made-up frames: no game needed)
# 1. a session to the first fight, player 1's light punch pressed now and then to choose (the frame the fight starts
#    found, then the run made again to save the board a couple of seconds into it);
# 2. from there: Record, player 1 jumping, crouching, a quarter circle and a punch; Replay, played twice over, each
#    pass held against the recording (what player 2 was given, left and right turned round only if the pass starts with
#    it on player 1's other side; and where it went: its height, and how far it moved, from
#    the game's memory); Jumps for ten seconds (how many jumps; in a game with no plain jump, its Evades: how many
#    evades, by the game's move); Crouches for ten seconds, player 1 crouching meanwhile,
#    then player 1 crouching with the dummy on its own controls (neither may start a replay); and the Coin keys, a tap
#    (Replay) and another (stopped).
# Pictures along the way go to OUT. A line per check, and a last line "dummy GAME: ok" or "dummy GAME: FAILED".
import os
import re
import subprocess
import sys

LP, UP, DOWN, LEFT, RIGHT = 0x0200, 0x2000, 0x1000, 0x0800, 0x0400
HELD = 0x3FF0  # (the stick and the six buttons)
# (the games with the plainer recording, runtime/training.h's Recorder: Record and Replay switches, the Action row's Jump
# and Crouch; its recording kept without the standing about before the first press)
RECORDER = {"ggxx", "ggxxac", "fotns", "mbaa"}
# (the press that jumps, where it is not up: Virtua Fighter 4 has no plain jump, up tapped evading, so its recording jumps
# with a jumping kick, up and kick)
JUMP = {"vf4": UP | 0x0100, "pstone2": 0x0100}
# (Power Stone 2 jumps with a button, up only walks: its Jumps presses the button again and again. It has no crouch: a
# Crouches from elsewhere must stand)
JUMP_BUTTON = {"pstone2"}
NO_CROUCH = {"pstone2", "senko"}
# (seen from above, with no jump at all: a Jumps from elsewhere must stand too)
NO_JUMP = {"senko"}
# (its floors move, a submarine on the waves among them: a jump is a rise of more than this in one frame, not a height
# other than the one the pass began at)
LEAP = {"pstone2": 5.0}
# (a game whose Jumps is Evades, as it has no plain jump: the moves an evade is, by the game's number, NAOMICOMP_DUMMY_LOG's
# "move"; ten seconds of it must have ten evades, each from a press of up)
EVADES = {"vf4": {0x21, 0x23}}
LINE = re.compile(r"^dummy (\d+) fight (\d) does (\d+) rec (\d) play (\d) slot (\d) at (\d+) len (\d+) one ([0-9a-f]+) "
                  r"two ([0-9a-f]+) x (\S+) y (\S+)(?: move (-?\d+))?(?: p1 (\S+))?")


def run(headless, game, roms, args, log):
    env = dict(os.environ, NAOMICOMP_DUMMY_LOG="1", NAOMICOMP_PRINT_HUD="1")
    cmd = [headless, "--game", f"games/{game}/game.cfg", "--roms", roms] + args
    if not (os.environ.get("CHECK_DUMMY_LOGS") and os.path.exists(log)):  # (CHECK_DUMMY_LOGS=1: a run's logs looked at again)
        with open(log, "w") as out:
            subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=out, env=env, check=False)
    frames = {}
    with open(log) as f:
        for line in f:
            m = LINE.match(line)
            if m:
                g = m.groups()
                frames[int(g[0])] = dict(fight=int(g[1]), does=int(g[2]), rec=int(g[3]), play=int(g[4]), at=int(g[6]),
                                         len=int(g[7]), one=int(g[8], 16), two=int(g[9], 16), x=float(g[10]), y=float(g[11]),
                                         move=int(g[12]) if g[12] is not None else -1,
                                         p1=float(g[13]) if g[13] is not None else None)
    return frames


def run_passes(frames, start, end):
    # A replay's passes: the frames on which a press of the recording was played (its place moved on), a list a pass,
    # each frame's "at" the place after its press (the last of a pass, where it went back to the start, put right)
    passes, current = [], None
    for f in range(start, end):
        s, before = frames.get(f), frames.get(f - 1)
        if not s or not s["play"] or not before or s["at"] == before["at"]:
            continue
        if before["play"] and s["at"] == before["at"] + 1:
            if current is None:
                current = []
                passes.append(current)
            current.append(f)
        elif current is not None and s["at"] < before["at"]:
            s["wrapped"] = True
            s["at"] = before["at"] + 1  # (the pass's last press: back to the start after it)
            current.append(f)
            current = None
        elif before.get("wrapped"):
            continue  # (the pause after a pass, its place back at the start)
        else:
            current = [f]  # (a pass's first press, from a pause or from the start)
            passes.append(current)
    return passes


def mirrored(held):
    sides = held & (LEFT | RIGHT)
    return held ^ (LEFT | RIGHT) if sides in (LEFT, RIGHT) else held


def side(s):
    # Which side of player 1 the dummy stands on, from where the game says they are (1 right, -1 left; None: not said, or
    # both at one place)
    if s is None or s.get("p1") is None or s["x"] == s["p1"]:
        return None
    return 1 if s["x"] > s["p1"] else -1


def matching(played, record, began):
    # A pass's presses against the recording's: how many are what they have to be, and whether that is turned round. The
    # recording is of the dummy on one side of player 1 (`began`, its first frame); a pass that starts with it on the other
    # must have left and right turned round, all of it, and no other pass may. A game that does not say where both are: as
    # recorded
    was, now = side(began), side(played[0])
    turned = was is not None and now is not None and was != now
    good = 0
    for s in played:
        r = record.get(s["at"])
        if r:
            want = r["one"] & HELD
            good += (s["two"] & HELD) == (mirrored(want) if turned else want)
    return good, turned


def self_test():
    # `matching` on made-up frames: a quarter circle and a punch recorded with the dummy on the right (python3
    # tools/check_dummy.py --self-test; no game needed)
    held = [0, DOWN, DOWN | LEFT, LEFT, LEFT | LP, 0]
    record = {n + 1: dict(one=h, x=400.0, p1=240.0) for n, h in enumerate(held)}

    def played(turn, x, p1):
        return [dict(at=n + 1, two=mirrored(h) if turn else h, x=x, p1=p1) for n, h in enumerate(held)]

    every, some = len(held), len(held) - 3  # (three of them have left or right in them)
    cases = [("plain, the same side", played(False, 400.0, 240.0), record, (every, False)),
             ("turned round, the other side", played(True, 100.0, 240.0), record, (every, True)),
             ("turned round, the same side", played(True, 400.0, 240.0), record, (some, False)),
             ("plain, the other side", played(False, 100.0, 240.0), record, (some, True)),
             ("plain, no places", played(False, 0.0, None), record, (every, False)),
             ("turned round, no places", played(True, 0.0, None), record, (some, False)),
             ("turned round, both at one place", played(True, 240.0, 240.0), record, (some, False))]
    bad = 0
    for name, frames, rec, want in cases:
        got = matching(frames, rec, rec[1])
        bad += got != want
        print(f"  {'ok  ' if got == want else 'FAIL'} {name}: {got[0]} of {every} as they must be, turned round {got[1]}")
    # (and the line the games write, with and without player 1's place)
    line = "dummy 7 fight 1 does 5 rec 0 play 1 slot 0 at 3 len 9 one 0000 two 0800 x 1.50 y 0.00 move 4"
    for text, want in ((line, None), (line + " p1 -2.25", "-2.25")):
        m = LINE.match(text)
        bad += not m or m.group(14) != want
    print(f"check_dummy self-test: {'FAILED' if bad else 'ok'}")
    return 1 if bad else 0


def presses(spans):
    out = []
    for frame, count, bits in spans:
        out += ["--press", f"{frame}:{count}:{bits:04x}:1"]
    return out


def main():
    if sys.argv[1:] == ["--self-test"]:
        return self_test()
    game, headless, roms, outdir = sys.argv[1:5]
    os.makedirs(outdir, exist_ok=True)
    ok = True

    def check(what, good, detail=""):
        nonlocal ok
        ok = ok and good
        print(f"  {'ok  ' if good else 'FAIL'} {what}{': ' + detail if detail else ''}", flush=True)

    # 1. To the fight
    most = 12000
    mash = [(f, 3, LP) for f in range(0, most, 15)]
    first = run(headless, game, roms, ["--training", "--frames", str(most)] + presses(mash), f"{outdir}/to-fight.log")
    fights = sorted(f for f, s in first.items() if s["fight"])
    if not fights:
        check("a fight reached", False, f"none in {most} frames")
        print(f"dummy {game}: FAILED")
        return 1
    start = fights[0]
    # (Melty Blood and Fist of the North Star: their round calls run seconds into what the games count as the fight, the fighters held
    # meanwhile. The King of Fighters XI and Neowave, NeoGeo Battle Coliseum, both Rumble Fish and Samurai Shodown VI: their fights count
    # from the frame the players have their controls)
    t0 = start + {"mbaa": 600, "fotns": 1300, "kofxi": 120, "kofnw": 120, "ausfache": 120, "ggisuka": 120, "ngbc": 120, "rumblef": 120, "rumblef2": 120, "samsptk": 120}.get(game, 120)
    state = f"{outdir}/fight.state"
    run(headless, game, roms, ["--training", "--frames", str(t0 + 1), "--save-state", f"{t0}:{state}"] +
        presses([m for m in mash if m[0] + m[1] <= start]), f"{outdir}/save.log")
    print(f"  fight from frame {start}; the board saved at {t0}")

    # 2. The dummy, from there
    a = t0 + 30
    rec_from, play_from = a, a + 270
    # (player 1 on the left: the stick's left is towards player 1 for player 2, a quarter circle forward that walks it
    # nowhere, so that the passes start from the same place and not nearer a corner each time)
    moves = [(a + 30, 4, JUMP.get(game, UP)), (a + 100, 30, DOWN), (a + 145, 4, DOWN), (a + 149, 4, DOWN | LEFT), (a + 153, 6, LEFT),
             (a + 156, 3, LP), (a + 200, 3, LP)]
    jumps_from, crouch_from, own_from, stand_from = a + 1000, a + 1600, a + 2200, a + 2500
    p1_crouch = [(crouch_from + 100, 200, DOWN), (own_from + 50, 150, DOWN)]
    coin_once, coin_stop = stand_from + 100, stand_from + 300
    recorder = game in RECORDER
    changes = []
    if recorder:
        features = []
        for frame, name, value in [(rec_from, "dummy_record", 1), (play_from, "dummy_record", 0), (play_from, "dummy_replay", 1),
                                   (jumps_from, "dummy_replay", 0), (jumps_from, "dummy", 3), (crouch_from, "dummy", 2),
                                   (own_from, "dummy", 0), (stand_from, "dummy", 1)]:
            changes += ["--feature-at", f"{frame}:{name}={value}"]
    else:
        features = ["--features", "dummy_coin_keys=1"]
        for frame, value in [(rec_from, 4), (play_from, 5), (jumps_from, 3), (crouch_from, 2), (own_from, 0), (stand_from, 1)]:
            changes += ["--feature-at", f"{frame}:dummy={value}"]
    end = stand_from + 500
    shots = {"record-jump": a + (55 if game in JUMP else 40), "record-crouch": a + 115, "play1-jump": None, "play2-jump": None, "jumps": jumps_from + 300,
             "crouches": crouch_from + 150, "own-crouch": own_from + 100}
    args = ["--training", "--load-state", state, "--frames", str(end)]
    if not recorder:
        args += ["--coin", str(coin_once), "--coin", str(coin_stop)]
    args += features + changes + presses(moves + p1_crouch)
    # (the replays' jumps: where they are known only once the recording's length is; a first run without pictures finds it)
    frames = run(headless, game, roms, args, f"{outdir}/dummy-probe.log")
    passes = run_passes(frames, play_from, jumps_from)
    record = {frames[f]["len"]: frames[f] for f in range(rec_from, play_from) if frames.get(f, {}).get("rec")}
    jump_at = min((k for k, s in record.items() if s["one"] & JUMP.get(game, UP)), default=None)
    if recorder and record:
        lead = min(k for k, s in record.items() if s["one"] & HELD) - 1
        jump_at = None if jump_at is None else jump_at - lead
    for n, name in enumerate(["play1-jump", "play2-jump"]):
        hit = [f for f in (passes[n] if n < len(passes) else []) if jump_at is not None and frames[f]["at"] == jump_at + (20 if game in JUMP else 10)]
        shots[name] = hit[0] if hit else None
    for name, frame in shots.items():
        if frame:
            args += ["--shot", f"{frame}:{outdir}/{game}-{name}.png"]
    frames = run(headless, game, roms, args, f"{outdir}/dummy.log")
    passes = run_passes(frames, play_from, jumps_from)

    # Record: player 1's controls on player 2, kept
    rec = [frames[f] for f in range(rec_from, play_from) if f in frames and frames[f]["rec"]]
    given = all((s["two"] & HELD) == (s["one"] & HELD) for s in rec)
    still = all(s["fight"] for s in rec)
    length = max((s["len"] for s in rec), default=0)
    check("record", bool(rec) and given and still and length > 150,
          f"{len(rec)} frames recording, {length} kept, player 2 given player 1's controls: {given}")
    # Replay, twice: each pass against the recording, frame by frame
    record = {s["len"]: s for s in rec}  # (len after the frame's press was kept: the press of index len - 1)
    # (the Recorder's recording starts at its first press: its places a lead later than the recording's frames)
    lead = 0
    if recorder:
        while lead < len(rec) and not rec[lead]["one"] & HELD:
            lead += 1
    record = {k - lead: v for k, v in record.items()}
    for n in range(2):
        if n >= len(passes):
            check(f"replay {n + 1}", False, "no such pass")
            continue
        p = [frames[f] for f in passes[n]]
        base_r = record.get(p[0]["at"])
        inputs, turned = matching(p, record, rec[0]) if rec else (0, False)
        way = -1 if turned else 1  # (turned round, it goes the other way)
        sames = moved = 0
        worst = 0.0
        took_off = recorded_off = None
        leap = LEAP.get(game)
        was = was_r = None  # (the frame before: a leap is from there)
        for i, s in enumerate(p):
            r = record.get(s["at"])
            if not r or not base_r:
                continue
            dy = abs(s["y"] - r["y"])
            dx = abs((s["x"] - p[0]["x"]) - way * (r["x"] - base_r["x"]))
            worst = max(worst, dy, dx)
            sames += dy < 0.01 and dx < 0.01
            moved += abs(r["y"] - base_r["y"]) > 0.5
            from_y, from_r = (p[0]["y"], base_r["y"]) if leap is None or was is None else (was, was_r)
            was, was_r = s["y"], r["y"]
            if took_off is None and abs(s["y"] - from_y) > (leap or 0.5):
                took_off = s["at"]
            if recorded_off is None and abs(r["y"] - from_r) > (leap or 0.5):
                recorded_off = s["at"]
            if os.environ.get("CHECK_DUMMY_DEBUG") and (dy >= 0.01 or dx >= 0.01):
                print(f"    pass {n + 1} at {s['at']}: two {s['two']:04x} x {s['x'] - p[0]['x']:.2f} y {s['y']:.2f}; "
                      f"recorded one {r['one']:04x} x {r['x'] - base_r['x']:.2f} y {r['y']:.2f}")
        # What must match: each press given on the frame it had in the recording, counted from the pass's start,
        # on a frame of the same phase, in fours, as then (a game that reads the stick every other frame or on a
        # four-frame beat answers a frame apart otherwise), and the jump taking off on the recording's frame.
        # Where the dummy goes after that is the game's own: a pass starts wherever the dummy stands, so it may
        # walk into player 1 or a corner sooner, or still be sliding back from the last pass's punch; that is
        # shown, not failed.
        rec_frame = {s["len"] - lead: f for f, s in ((f, frames[f]) for f in range(rec_from, play_from) if f in frames and frames[f]["rec"])}
        phase = sum(1 for f in passes[n] if (f - rec_frame.get(frames[f]["at"], f)) % 4 == 0)
        takeoff = recorded_off is not None and took_off == recorded_off
        if not any(r["x"] or r["y"] for r in rec):
            takeoff = True  # (a game whose dummy's place the check is not told: its presses only)
        how = " turned round (it starts on player 1's other side)" if turned else ""
        good = inputs == len(p) and phase == len(p) and takeoff
        check(f"replay {n + 1}", good, f"{len(p)} frames, inputs as recorded{how} {inputs}, on the recording's frame phase (in fours) {phase}, "
                                       f"jump takes off at press {took_off} (recorded {recorded_off}); "
                                       f"place as recorded {sames} (most apart {worst:.2f}), frames off the ground {moved}")
    # Jumps for ten seconds: again and again
    span = [frames[f] for f in range(jumps_from + 5, crouch_from) if f in frames]
    if game in EVADES:
        # (Evades, the game having no plain jump: each evade a new one of its moves, from up pressed on the frames
        # before it, and none from anything else)
        evading = EVADES[game]
        starts = [i for i in range(1, len(span)) if span[i]["move"] in evading and span[i - 1]["move"] not in evading]
        from_up = sum(1 for i in starts if any(span[j]["two"] & UP for j in range(max(0, i - 4), i + 1)))
        others = sum(1 for s in span if s["two"] & HELD & ~UP)
        check("evades repeat", len(starts) >= 10 and from_up == len(starts) and not others and len(span) > 500 and
              not any(s["play"] or s["rec"] for s in span),
              f"{len(starts)} evades in {len(span)} frames, {from_up} from up, frames with anything else pressed {others}")
    elif game in NO_JUMP:
        idle = sum(1 for s in span if not s["two"] & HELD and not s["play"] and not s["rec"])
        check("jumps (none in this game: stands)", idle == len(span) and len(span) > 500, f"nothing held {idle} of {len(span)} frames")
    else:
        if game in LEAP:
            up = [span[i]["y"] - span[i - 1]["y"] > LEAP[game] for i in range(1, len(span))]
            jumps = sum(1 for i in range(1, len(up)) if up[i] and not up[i - 1])
        else:
            ground = max(set(s["y"] for s in span), key=[s["y"] for s in span].count) if span else 0
            jumps = sum(1 for i in range(1, len(span)) if span[i]["y"] != ground and span[i - 1]["y"] == ground)
        if game in JUMP_BUTTON:
            held = not any(s["two"] & HELD & ~JUMP[game] for s in span)
            how = f"nothing but the jump button pressed {held}"
        else:
            held = all(s["two"] & UP for s in span)
            how = f"up held {held}"
        check("jumps repeat", jumps >= 5 and held and not any(s["play"] or s["rec"] for s in span),
              f"{jumps} jumps in {len(span)} frames, {how}")
    # Crouches for ten seconds (player 1 crouching meanwhile), then player 1 crouching with the dummy on its own controls
    span = [frames[f] for f in range(crouch_from + 5, own_from) if f in frames]
    held = sum(1 for s in span if s["two"] & DOWN)
    if game in NO_CROUCH:
        held = len(span) if not any(s["two"] & HELD for s in span) else 0
    check("crouches (none in this game: stands)" if game in NO_CROUCH else "crouches", held == len(span) and len(span) > 500 and not any(s["play"] or s["rec"] for s in span),
          f"{'nothing' if game in NO_CROUCH else 'down'} held {held} of {len(span)} frames; replays started {sum(s['play'] for s in span)}")
    span = [frames[f] for f in range(own_from + 5, stand_from) if f in frames]
    check("player 1 crouching starts no replay", bool(span) and not any(s["play"] or s["rec"] for s in span),
          f"{len(span)} frames, replaying in {sum(s['play'] for s in span)}")
    # The Coin keys: a tap plays, another stops
    if recorder:
        print(f"dummy {game}: {'ok' if ok else 'FAILED'}")
        return 0 if ok else 1
    after = [frames.get(f, {}).get("play", 0) for f in range(coin_once + 20, coin_once + 120)]
    stopped = [frames.get(f, {}).get("play", 0) for f in range(coin_stop + 20, end)]
    before = [frames.get(f, {}).get("play", 0) for f in range(stand_from + 5, coin_once)]
    check("coin tap", not any(before) and all(after) and not any(stopped),
          f"replaying before {sum(before)}, after a tap {sum(after)}/{len(after)}, after the second {sum(stopped)}")
    for name, frame in shots.items():
        if frame:
            print(f"  picture {name}: {outdir}/{game}-{name}.png (frame {frame})")
    print(f"dummy {game}: {'ok' if ok else 'FAILED'}")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
