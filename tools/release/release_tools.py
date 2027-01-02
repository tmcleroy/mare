#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""What tools/release/release.sh asks of each machine, the same on a Mac, Linux and Windows' Linux (Python 3.9 on, nothing else).

    release_tools.py translations TREE [GAMES]     a line a game: its hash, how many files, the newest one's time, its name;
                                                   "MISSING why" where a game has no translated code
    release_tools.py place ARCHIVE TREE            the sources of ARCHIVE (git archive's .tar) into TREE: only the files that differ are
                                                   written, so nothing else is compiled again; what an earlier ARCHIVE put there and this
                                                   one hasn't is taken away; build/, work/ and anything else there is left alone
    release_tools.py start TREE NAME               runs TREE/build/jobs/NAME.sh by itself, so that it goes on when the connection ends;
                                                   if it runs already, nothing
    release_tools.py forget TREE NAME              takes away how an earlier run of it ended; if it runs now, nothing
    release_tools.py state TREE NAME               "running SECONDS", "done CODE SECONDS", "died SECONDS" or "none", then the free GB
    release_tools.py stop TREE NAME                ends it and what it started
"""
import hashlib
import json
import os
import pathlib
import shutil
import signal
import subprocess
import sys
import tarfile
import time


def games(tree):
    for folder in ("games", "naomi/games"):
        for cfg in sorted((tree / folder).glob("*/game.cfg")):
            yield folder.startswith("naomi"), cfg.parent.name, cfg


def translations(tree, only):
    # (MARE_CONFIGS: the tree whose games these are, where the translations are in another)
    for naomi, game, cfg in games(pathlib.Path(os.environ.get("MARE_CONFIGS", tree))):
        if only and game not in only:
            continue
        lines = [line.replace(" ", "") for line in cfg.read_text(encoding="utf-8").splitlines()]
        work = tree / ("naomi/work" if naomi else "work") / game
        code, sound = sorted(work.glob("gen/*.cpp" if naomi else "native/*.cpp")), sorted(work.glob("sound/*.cpp"))
        why = None
        if not code:
            why = "no translated code"
        elif any(line.startswith("interpreted=") for line in lines):
            why = "game.cfg says that part of it is interpreted"
        elif naomi and not sound and "sound_driver=c++" not in lines:
            why = "its sound driver is not translated"
        elif naomi and not (work / "translated").exists():
            why = "its translation did not finish"
        if why:
            print(f"MISSING {game}: {why}")
            continue
        # (every file a build may read, by name and content; not when it was made)
        files = sorted(p for part in ("native", "gen", "sound") for p in (work / part).rglob("*") if p.is_file() and not p.name.startswith("._"))
        whole = hashlib.sha256()
        for path in files:
            whole.update(path.relative_to(work).as_posix().encode() + b"\0" + hashlib.sha256(path.read_bytes()).digest())
        print(whole.hexdigest()[:24], len(files), int(max(p.stat().st_mtime for p in files)), ("naomi/work/" if naomi else "work/") + game)


def place(archive, tree):
    if (tree / ".git").exists():
        sys.exit(f"error: {tree} is a repository's own folder: nothing is put there")
    tree.mkdir(parents=True, exist_ok=True)
    listed = tree / "build/jobs/source-files.txt"
    before = set(listed.read_text(encoding="utf-8").splitlines()) if listed.exists() else set()
    now, written = set(), 0
    with tarfile.open(archive) as tar:
        for member in tar:
            name = member.name
            if member.isdir():
                continue
            parts = pathlib.PurePosixPath(name).parts
            if not member.isfile() or name.startswith("/") or ".." in parts or parts[0] in ("build", "work") or parts[:2] in (("naomi", "build"), ("naomi", "work")):
                sys.exit(f"error: {name} has no place in a release's sources")
            data, path = tar.extractfile(member).read(), tree / name
            now.add(name)
            if not (path.is_file() and not path.is_symlink() and path.read_bytes() == data):
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(data)
                written += 1
            path.chmod(0o755 if member.mode & 0o100 else 0o644)
    gone = [name for name in before - now if (tree / name).is_file()]
    for name in gone:
        (tree / name).unlink()
    listed.parent.mkdir(parents=True, exist_ok=True)
    listed.write_text("".join(name + "\n" for name in sorted(now)), encoding="utf-8")
    print(f"{len(now)} source files: {written} new or changed, {len(gone)} taken away")


class Job:
    def __init__(self, tree, name):
        self.jobs = tree / "build/jobs"
        self.tree, self.name = tree, name
        self.script, self.log, self.pid, self.end = (self.jobs / (name + end) for end in (".sh", ".log", ".pid", ".end"))

    def about(self):
        return json.loads(self.pid.read_text()) if self.pid.exists() else None

    def alive(self):
        about = self.about()
        if not about:
            return False
        # (the same process, not another that has its number since: its command names this job)
        said = subprocess.run(["ps", "-o", "args=", "-p", str(about["pid"])], capture_output=True, text=True).stdout
        return f"run {self.tree} {self.name}" in said

    def start(self):
        if self.alive():
            print("running already")
            return
        for path in (self.pid, self.end):
            path.unlink(missing_ok=True)
        command = [sys.executable, "-I", os.path.abspath(__file__), "run", str(self.tree), self.name]
        # (SteamOS ends whatever a connection started when it closes, but for the user's own services: a service, where there are any)
        service = ["systemd-run", "--user", "--collect", "--quiet", f"--unit=mare-release-{self.name}"]
        if not (shutil.which("systemd-run") and subprocess.run(service + command, stdin=subprocess.DEVNULL, capture_output=True).returncode == 0):
            subprocess.Popen(command, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, start_new_session=True)
        for _ in range(100):
            if self.pid.exists():
                break
            time.sleep(0.1)
        print("started" if self.pid.exists() else "error: it did not start")

    def forget(self):  # (an earlier release's end of this job is not this one's)
        if self.alive():
            print("running already")
            return
        for path in (self.pid, self.end):
            path.unlink(missing_ok=True)
        print("forgotten")

    def run(self):  # (Windows' Linux: begun by a scheduled task of Windows', release_steps.sh)
        if self.alive():
            return
        self.end.unlink(missing_ok=True)
        if os.getpgrp() != os.getpid():
            os.setsid()
        start = time.time()
        part = self.pid.with_suffix(".part")
        part.write_text(json.dumps({"pid": os.getpid(), "start": start}))
        part.replace(self.pid)
        with open(self.log, "ab") as log:
            log.write(f"== {time.strftime('%F %T')} {self.name}\n".encode())
            log.flush()
            code = subprocess.run(["sh", str(self.script)], cwd=self.tree, stdin=subprocess.DEVNULL, stdout=log, stderr=log).returncode
        part = self.end.with_suffix(".part-end")
        part.write_text(f"{code} {time.time() - start:.0f}")
        part.replace(self.end)

    def state(self):
        alive = self.alive()  # (asked first: a job that ends between the two has its end written)
        if self.end.exists():
            print("done", self.end.read_text())
        elif alive:
            print("running", round(time.time() - self.about()["start"]))
        elif self.about():
            print("died", round(max(self.log.stat().st_mtime - self.about()["start"], 0)))
        else:
            print("none")
        print("free", shutil.disk_usage(self.tree).free // 10**9)

    def stop(self):
        if self.alive():
            os.killpg(self.about()["pid"], signal.SIGTERM)
            print("stopped")


def main():
    what, *rest = sys.argv[1:] or [""]
    if what == "translations" and rest:
        translations(pathlib.Path(rest[0]), rest[1:])
    elif what == "place" and len(rest) == 2:
        place(rest[0], pathlib.Path(rest[1]))
    elif what in ("start", "forget", "run", "state", "stop") and len(rest) == 2:
        getattr(Job(pathlib.Path(rest[0]).absolute(), rest[1]), what)()
    else:
        sys.exit(__doc__)


main()
