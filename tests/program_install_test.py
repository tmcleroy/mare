#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""One game's program installed from a release, and updates that leave out the games that aren't here (launcher/src/program_install.h):
made-up releases, packed by the real script, from a server on this machine that can be told to misbehave.

    tests/program_install_test.py PROGRAM WORK        (make check-programs; PROGRAM: tests/program_install_test.cpp's)
"""
import http.server
import json
import os
import pathlib
import random
import re
import shutil
import subprocess
import sys
import threading
import time

ROOT = pathlib.Path(__file__).resolve().parent.parent
tool, work = pathlib.Path(sys.argv[1]).resolve(), pathlib.Path(sys.argv[2]).resolve()
shutil.rmtree(work, ignore_errors=True)
work.mkdir(parents=True)
MAC = sys.platform == "darwin"
PLATFORM = "macos" if MAC else "linux-arm64" if os.uname().machine in ("aarch64", "arm64") else "linux-x86_64"
ARCHIVE = "MARE-macOS.zip" if MAC else f"MARE-{PLATFORM}.tar.gz"
LIST = f"update-{PLATFORM}.txt"
failed = 0


def check(good, what, more=""):
    global failed
    print(("ok: " if good else "FAILED: ") + what + ("" if good else f"\n    {more}"))
    failed += not good


mode, asked, sent = "", [], 0


class Handler(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        global sent
        file = work / "releases" / self.path.lstrip("/")
        if not file.is_file():
            return self.send_error(404)
        data, wanted = file.read_bytes(), re.match(r"bytes=(\d+)-(\d+)", self.headers.get("Range", ""))
        if wanted:
            asked.append((int(wanted[1]), int(wanted[2])))
        if wanted and mode != "no ranges":
            self.send_response(206)
            data = data[int(wanted[1]) : int(wanted[2]) + 1]
            if mode == "damaged":
                data = bytes(len(data))
        else:
            self.send_response(200)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        try:
            for at in range(0, len(data), 1 << 16):
                if mode == "breaks off" and at >= 1 << 17:
                    return
                if mode == "slow":
                    time.sleep(0.06)
                self.wfile.write(data[at : at + (1 << 16)])
                sent += len(data[at : at + (1 << 16)])
        except OSError:
            pass

    def log_message(self, *args):
        pass


server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
threading.Thread(target=server.serve_forever, daemon=True).start()
ADDRESS = f"http://127.0.0.1:{server.server_port}"
env = {**os.environ, "RECOMP_UPDATE_RELEASES": f"{ADDRESS}/releases.json"}


def run(*args, **more):
    done = subprocess.run([tool, *map(str, args)], env={**env, **more}, capture_output=True, text=True, timeout=60)
    return done.stdout.strip() + done.stderr.strip()


def program(seed, size=8_000_000):  # (half of it random, so that it packs to about that)
    made = random.Random(seed)
    return b"".join(made.randbytes(512) + bytes(512) for _ in range(size // 1024))


def tree(top, files):
    shutil.rmtree(top, ignore_errors=True)
    for name, data in files.items():
        file = top / name
        file.parent.mkdir(parents=True, exist_ok=True)
        file.write_bytes(data)
        if "." not in file.name:
            file.chmod(0o755)
    return top


def release(version, files, starter=None):
    out = work / "releases" / version
    top = tree(work / "pack" / ("MARE.app" if MAC else "MARE"), files)
    make = [sys.executable, ROOT / "recomp-common/launcher/make_update.py"]
    subprocess.run([*make, top, out / ARCHIVE, "--platform", PLATFORM, "--version", version], check=True, stdout=subprocess.DEVNULL)
    if starter:
        tree(top, starter)
        subprocess.run([*make, top, out / "s/MARE-starter-macOS.zip", "--platform", PLATFORM, "--version", version], check=True, stdout=subprocess.DEVNULL)
        (out / "s/MARE-starter-macOS.zip").rename(out / "MARE-starter-macOS.zip")
        (out / "s" / LIST).rename(out / "update-macos-starter.txt")


def announce(*versions):
    # (the updater takes a file:// release in tests, and no http:// one: the same releases are listed both ways)
    for name, base in (("releases.json", ADDRESS), ("files.json", f"file://{work}/releases")):
        (work / "releases" / name).write_text(json.dumps([
            {"tag_name": f"v{v}", "draft": False, "prerelease": True, "html_url": "https://example.org/",
             "assets": [{"name": f.name, "browser_download_url": f"{base}/{v}/{f.name}"} for f in sorted((work / "releases" / v).iterdir()) if f.is_file()]}
            for v in versions]))


def update(where, beside, *games):
    return run("update", where, beside, V, 1, *games, RECOMP_UPDATE_RELEASES=f"file://{work}/releases/files.json")


# --- One program (the folder layout, which every system has but for a Mac app) ---
at = "Contents/MacOS/" if MAC else ""
GAMES = ("one", "two", "three")
first = {f"{at}mare-launcher": b"launcher 1", **{f"{at}{g}": program(g) for g in GAMES}, ("Contents/Resources/" if MAC else "") + "version.txt": b"1"}
release("0.1.0-alpha.2", first)
announce("0.1.0-alpha.2")
home, app = work / "home", tree(work / "app", {"mare-launcher": b"launcher 1"})
V = "0.1.0-alpha.2"
packed = {g: int(re.search(rf"^file \S+ \d+ x \d+ (\d+) {re.escape(at + g)}$", (work / "releases" / V / LIST).read_text(), re.M)[1]) for g in GAMES}
whole = (work / "releases" / V / ARCHIVE).stat().st_size


def part():
    return sum(f.stat().st_size for f in (home / "Programs").rglob("*.part")) if (home / "Programs").exists() else 0


said, sent = run("install", home, app, V, "two"), 0
check(said == "installed" and (app / "two").read_bytes() == first[at + "two"] and os.access(app / "two", os.X_OK), "one program installed, byte for byte, able to run", said)
check(sorted(f.name for f in app.iterdir()) == ["mare-launcher", "two"] and part() == 0, "nothing else put beside the launcher, nothing left over")

mode = "slow"
said = run("install", home, app, V, "one", 1_100_000)
kept = part()
check(said == "canceled" and not (app / "one").exists() and 0 < kept < packed["one"], f"canceled: nothing installed, {kept} bytes kept", said)
mode, asked[:] = "", []
start = int(re.search(rf"^file \S+ \d+ x (\d+) \d+ {re.escape(at)}one$", (work / "releases" / V / LIST).read_text(), re.M)[1])
said = run("install", home, app, V, "one")
check(said == "installed" and asked[0][0] == start + kept and (app / "one").read_bytes() == first[at + "one"], "tried again, it goes on from there", f"{said} {asked} {start}+{kept}")
(app / "one").unlink()

mode = "damaged"
said = run("install", home, app, V, "one")
check("arrived damaged" in said and not (app / "one").exists() and part() == 0 and not list(app.glob(".*")), "damaged on the way: said, nothing installed, nothing kept", said)
mode, sent = "no ranges", 0
said = run("install", home, app, V, "one")
check("one program by itself" in said and sent < 4_000_000 and not (app / "one").exists(), f"a server without ranges: said, not all {whole} bytes downloaded ({sent})", said)
mode = "breaks off"
said = run("install", home, app, V, "one")
check("internet connection" in said or "error 18" in said, "a connection that breaks off: said", said)
mode = ""
said = run("install", home, app, V, "one")
check(said == "installed", "and the next try installs it", said)
(app / "one").unlink()
said = run("install", home, app, V, "one", RECOMP_UPDATE_RELEASES="http://127.0.0.1:9/releases.json")
check("internet connection" in said, "no connection: said", said)
said = run("install", home, app, "0.1.0-alpha.7", "one")
check("no program to install for this version" in said, "a version with no release: said", said)
if MAC:  # (a disk with 10 MB)
    subprocess.run(["hdiutil", "create", "-size", "10m", "-fs", "HFS+", "-volname", "mare-small", "-ov", "-quiet", work / "small.dmg"], check=True)
    subprocess.run(["hdiutil", "attach", "-nobrowse", "-quiet", "-mountpoint", work / "small", work / "small.dmg"], check=True)
    try:
        said = run("install", home, work / "small", V, "one")
        check("disk space" in said and "MB needed" in said and not (work / "small/one").exists(), "a full disk: said, with how much it needs", said)
    finally:
        subprocess.run(["hdiutil", "detach", "-quiet", work / "small"], check=True)
(app / "locked").mkdir()
(app / "locked").chmod(0o555)
said = run("install", home, app / "locked", V, "one")
check("written to its folder" in said, "a folder that can't be written to: said", said)
(app / "locked").chmod(0o755)

# --- Updates ---
second = {**first, f"{at}three": program("three, changed")}
release("0.1.0-alpha.3", second)
announce("0.1.0-alpha.3", V)
third = {**second, f"{at}two": program("two, changed"), f"{at}mare-launcher": b"launcher 3", f"{at}four": program("new")}
if not MAC:
    some = tree(work / "some", {k: v for k, v in first.items() if k not in ("one", "three")})
    (some / "rom").mkdir()
    said = update(home, some, *GAMES)
    check(said.startswith("up to date"), "a new version that changes only a game that isn't here: nothing is said", said)
    release("0.1.0-alpha.4", third)
    announce("0.1.0-alpha.4", V)
    said = update(home, some, *GAMES)
    check("2 files change" in said and "installed: " in said, "one that changes the game here and the launcher: those two", said)
    check((some / "two").read_bytes() == third["two"] and not any((some / g).exists() for g in ("one", "three", "four")), "and no game is added")
    every = tree(work / "every", first)
    said = update(home, every, *GAMES)
    check(all((every / k).read_bytes() == v for k, v in third.items()) and "installed: " in said, "a player with every game gets the new one too, as before", said)
else:
    # A Mac app: the whole one is its signature's; the starter has a list of its own, and its programs are in the player's folder
    small = {k: v for k, v in first.items() if not any(k == at + g for g in GAMES)}
    small3 = {**small, f"{at}mare-launcher": b"starter launcher 3"}
    release(V, first, small)
    release("0.1.0-alpha.3", second, small)
    release("0.1.0-alpha.4", third, small3)
    announce(V)
    app, home = tree(work / "starter/MARE.app", small), work / "starter-home"
    macos = app / "Contents/MacOS"
    said = run("start", home, macos, V)
    check(f"folder {home}/Programs" in said and f"base {app}/Contents/Resources/" in said, "a Mac app: programs go in the player's folder, and are told where the app is", said)
    said = run("install", home, macos, V, "two")
    check(said == "installed" and (home / "Programs/two").read_bytes() == first[at + "two"] and [f.name for f in macos.iterdir()] == ["mare-launcher"], "installed there, the app as it was", said)
    announce("0.1.0-alpha.3", V)
    said = update(home, macos, *GAMES)
    check(said.startswith("up to date"), "a new version that changes only a game that isn't here: nothing is said", said)
    announce("0.1.0-alpha.4", V)
    good = (work / "releases/0.1.0-alpha.4" / ARCHIVE).read_bytes()
    (work / "releases/0.1.0-alpha.4" / ARCHIVE).write_bytes(bytes(len(good)))
    said = update(home, macos, *GAMES)
    check("failed: " in said and (macos / "mare-launcher").read_bytes() == b"launcher 1" and (home / "Programs/two").read_bytes() == first[at + "two"], "a damaged update changes nothing", said)
    (work / "releases/0.1.0-alpha.4" / ARCHIVE).write_bytes(good)
    said = update(home, macos, *GAMES)
    check("2 files change" in said and "installed: " in said, "one that changes the game here and the launcher: both counted", said)
    check((macos / "mare-launcher").read_bytes() == b"starter launcher 3" and [f.name for f in macos.iterdir()] == ["mare-launcher"], "the app is the new starter, no game added")
    check((home / "Programs/two").read_bytes() == first[at + "two"], "the program waits for the new launcher")
    run("start", home, macos, "0.1.0-alpha.4")
    check((home / "Programs/two").read_bytes() == third[at + "two"] and sorted(f.name for f in (home / "Programs").iterdir()) == ["two"], "and is put in place at its first start")
    full = tree(work / "full/MARE.app", first)
    said = update(home, full / "Contents/MacOS", *GAMES)
    check(all((full / k).read_bytes() == v for k, v in third.items()) and "installed: " in said, "the full app gets everything, a new game too, as before", said)
server.shutdown()
shutil.rmtree(work)
sys.exit(f"{failed} FAILED" if failed else 0)
