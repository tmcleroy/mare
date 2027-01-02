#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""A game's online build: one number for everything its program is made of, which both sides of a match must have the same of.

    tools/online_build.py ID... [--root FOLDER | --work FOLDER] [--out FILE] [--list]     (translations: FOLDER's work/ and naomi/work, or FOLDER itself)
    tools/online_build.py ID... --check BUILD_FOLDER     (after a build: is every file the compiler read counted?)

It is a hash of this repository's sources that go into the program, and of the game's translated code. It is worked out from the
files alone, never from what one system compiles or leaves out, so that the same release has the same number on macOS, Linux and
Windows. Two programs with the same number are made of the same sources: what "both have the same version" promised, for one game.
"""
import argparse
import hashlib
import pathlib
import re
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
CODE = (".cpp", ".c", ".h", ".inc", ".hpp", ".mm", ".glsl")
INCLUDE = re.compile(r'^\s*#\s*include\s*"([^"]+)"', re.M)
# (beside a program's own code, and not in it: looked for in a folder, these are passed over. One that is included is counted all the same)
APART = re.compile(r"(^|/)(launcher/src/(?!online\.|run_program\.)|tests?/|checks/|tools/|headless|explore|sound_explore)")
# A file of these brings all of its folder: each is compiled as one part, with files that no header names
WHOLE = re.compile(r"^(naomi/)?(cpus/|chips/|(naomi/)?recomp-common/lzma/)")


def roots(game):
    """Where a program's code starts: what it includes is followed from here, and a header brings the file it is the head of."""
    naomi = (ROOT / "naomi/games" / game).is_dir()
    top = ROOT / "naomi" if naomi else ROOT
    config = (top / "games" / game / "game.cfg").read_text(encoding="utf-8")
    if naomi:
        folders = ["machine", "runtime", "port", "video", "recomp-common", "third_party"]
    else:
        board = re.search(r"^board *= *(\w+)", config, re.M)[1]
        folders = ["boards/" + ("stv" if board == "stv" else "model2" if board == "model2a" else "kaneko" if board == "kaneko" else "zn"), "runtime", "runtime/fight"]
    found = [file for folder in folders for file in sorted((top / folder).glob("*")) if file.suffix in CODE and not APART.search(file.relative_to(ROOT).as_posix())]
    if not naomi:
        found += [ROOT / "frontend/main.cpp", ROOT / "frontend/netplay.cpp"]
        if board == "model2a":  # (the ST-V's sound chip is on this board too, and no header names its second file: chip_scsp in CMakeLists.txt)
            found.append(ROOT / "boards/stv/sound_chip_state.cpp")
    found += [ROOT / "frontend/crash_log.cpp", ROOT / "runtime/online_build.cpp", *(file for file in sorted((top / "games" / game).rglob("*")) if file.is_file() and (file.suffix in CODE or file.name == "game.cfg"))]
    return top, found


def sources(game):
    top, left = roots(game)
    seen = {}
    while left:
        file = left.pop()
        try:
            name = file.resolve().relative_to(ROOT).as_posix()
        except ValueError:
            continue
        if name in seen:
            continue
        text = file.read_bytes().replace(b"\r", b"")
        seen[name] = text
        beside = file.parent.glob("*") if WHOLE.search(name) else [file.with_suffix(suffix) for suffix in (".cpp", ".c", ".mm")] if file.suffix == ".h" else []
        left += [other for other in beside if other.suffix in CODE and other.is_file() and not APART.search(other.relative_to(ROOT).as_posix())]
        for wanted in INCLUDE.findall(text.decode("utf-8", "replace")):
            places = [file.parent, top, ROOT, ROOT / "cpus", top / "machine", top / "runtime", top / "third_party", top / "recomp-common", top / "recomp-common/launcher", ROOT / "boards/stv", ROOT / "cpus/sh2", ROOT / "cpus/r3000", ROOT / "cpus/z80"]
            left += [place / wanted for place in places if (place / wanted).is_file()][:1]
    return seen


def options(game):
    """How it is compiled: the build files' own words for options, definitions and what is fetched, for the programs."""
    naomi = (ROOT / "naomi/games" / game).is_dir()
    words = []
    for name in ["naomi/CMakeLists.txt"] if naomi else ["CMakeLists.txt"]:
        text = re.sub(r"(^|\s)#[^\n]*", r"\1", (ROOT / name).read_text(encoding="utf-8").replace("\r", ""))
        for found in re.finditer(r"\b(target_compile_options|target_compile_definitions|add_compile_options|add_compile_definitions|set_source_files_properties|FetchContent_Declare|set)\s*\(", text):
            at, depth = found.end(), 1
            while depth and at < len(text):
                depth += {"(": 1, ")": -1}.get(text[at], 0)
                at += 1
            one = " ".join(text[found.end() : at - 1].split())
            first = one.split(" ")[0]
            if found[1] == "set" and not re.search(r"FLAGS|OPTIMIZE|STANDARD|CONTRACT", first):
                continue
            if not re.search(r"launcher|test|check|explore|probe|headless|compare|misses|imgui|inter", first, re.I):
                words.append(f"{found[1]}({one})")
    return {"options": "\n".join(words).encode()}


def translation(game, work):
    parts = ("gen", "sound") if (ROOT / "naomi/games" / game).is_dir() else ("native", "sound")
    return {f"{part}/{file.name}": file.read_bytes().replace(b"\r", b"") for part in parts for file in sorted((work / game / part).glob("*")) if file.suffix in CODE}


def number(game, work):
    whole = hashlib.sha256()
    for files in (sources(game), options(game), translation(game, work)):
        for name, text in sorted(files.items()):
            whole.update(f"{name} {len(text)} {hashlib.sha256(text).hexdigest()}\n".encode())
    return whole.hexdigest()[:8]


def read_by_compiler(build):
    """ninja's own record of a build: what each object was made from."""
    record = {}
    for block in subprocess.run(["ninja", "-C", build, "-t", "deps"], check=True, capture_output=True, text=True).stdout.split("\n\n"):
        lines = block.split("\n")
        record[lines[0].split(": #deps")[0]] = [line.strip() for line in lines[1:]]
    return record


def left_out(game, work, build, record):
    """Every file of this repository that the compiler read for the program and that isn't counted. What is in a build folder isn't the
    repository's: SDL and liblzma are there when tools/release/mac_deps.sh made them."""
    apart = [pathlib.Path(build).resolve(), work.resolve(), ROOT / "build", ROOT / "naomi/build"]
    made = [line.strip() for line in subprocess.run(["ninja", "-C", build, "-t", "inputs", game], check=True, capture_output=True, text=True).stdout.split("\n")]
    files = {line for line in made if line.endswith(CODE)}
    for line in made:
        files.update(record.get(line, []))
    read = set()
    for at in {pathlib.Path(build, file).resolve() for file in files}:
        if at.is_file() and at.is_relative_to(ROOT) and not any(at.is_relative_to(folder) for folder in apart):
            read.add(at.relative_to(ROOT).as_posix())
    counted = sources(game)
    left = sorted(read - counted.keys())
    print(f"{game}: the compiler read {len(read)} files of this repository; {len(counted)} are counted, {len(left)} left out")
    return left if read else ["(nothing was read: not built here?)"]


def main():
    args = argparse.ArgumentParser()
    args.add_argument("games", nargs="*", help="every game, if none is named")
    args.add_argument("--work", type=pathlib.Path)
    args.add_argument("--root", type=pathlib.Path, default=ROOT)
    args.add_argument("--out", type=pathlib.Path)
    args.add_argument("--list", action="store_true")
    args.add_argument("--check")
    args = args.parse_args()
    record = read_by_compiler(args.check) if args.check else {}
    left = []
    every = [config.parent.name for folder in ("games", "naomi/games") for config in sorted((ROOT / folder).glob("*/game.cfg"))]
    for game in args.games or every:
        work = args.work or args.root / ("naomi/work" if (ROOT / "naomi/games" / game).is_dir() else "work")
        if args.check:
            left += left_out(game, work, args.check, record)
        elif args.list:
            print(*sorted(sources(game)), *options(game)["options"].decode().split("\n"), sep="\n")
        elif args.out:
            text = f"0x{number(game, work)}u // ({game}: tools/online_build.py)\n"
            args.out.parent.mkdir(parents=True, exist_ok=True)
            if not args.out.is_file() or args.out.read_text() != text:
                args.out.write_text(text)
        else:
            print(game, number(game, work))
    if left:
        sys.exit("error: in the program and not in its online number (tools/online_build.py):\n  " + "\n  ".join(sorted(set(left))))


if __name__ == "__main__":
    main()
