#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""tools/online_build.py: a game's number is another when anything in its program is, and the same when nothing is. (make check-online-build)
On a copy of the sources: each changed in turn. That nothing the compiler reads is left out is `tools/online_build.py ID --check BUILD`'s to say."""
import importlib.util
import pathlib
import shutil
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
failed = 0


def check(good, what):
    global failed
    print(("ok: " if good else "FAILED: ") + what)
    failed += not good


with tempfile.TemporaryDirectory() as folder:
    top = pathlib.Path(folder).resolve() / "mare"
    aside = shutil.ignore_patterns("build", "work", "_deps", "*.png", "*.jpg")
    for part in ("boards", "chips", "cpus", "frontend", "games", "launcher", "naomi", "recomp-common", "runtime", "third_party", "tools"):
        shutil.copytree(ROOT / part, top / part, ignore=aside)
    shutil.copy(ROOT / "CMakeLists.txt", top)
    for game, part in (("work/ehrgeiz", "native"), ("work/shienryu", "native"), ("work/vf2", "native"), ("naomi/work/ikaruga", "gen")):
        (top / game / part).mkdir(parents=True)
        (top / game / part / "code0.cpp").write_text("int code;\n")
    spec = importlib.util.spec_from_file_location("online_build", top / "tools/online_build.py")
    build = importlib.util.module_from_spec(spec)
    sys.dont_write_bytecode = True
    spec.loader.exec_module(build)
    GAMES = {"ehrgeiz": top / "work", "shienryu": top / "work", "vf2": top / "work", "ikaruga": top / "naomi/work"}

    def numbers():
        return {game: build.number(game, work) for game, work in GAMES.items()}

    was = numbers()
    check(len(set(was.values())) == len(GAMES) and numbers() == was, f"a number for each game, the same when asked again: {was}")

    def changed(name, more=b"\n// another\n"):
        file = top / name
        before = file.read_bytes()
        file.write_bytes(before + more)
        now = numbers()
        file.write_bytes(before)
        return {game for game in GAMES if now[game] != was[game]}

    for name, wanted in (
        ("games/ehrgeiz/game.cfg", {"ehrgeiz"}),
        ("games/ehrgeiz/src/features.cpp", {"ehrgeiz"}),
        ("work/ehrgeiz/native/code0.cpp", {"ehrgeiz"}),
        ("naomi/work/ikaruga/gen/code0.cpp", {"ikaruga"}),
        ("boards/zn/zn.cpp", {"ehrgeiz"}),
        ("cpus/r3000/run.cpp", {"ehrgeiz"}),
        ("cpus/sh2/sh2.cpp", {"shienryu"}),
        ("naomi/machine/naomi.h", {"ikaruga"}),
        ("boards/stv/sound_chip.cpp", {"shienryu", "vf2"}),
        ("boards/stv/sound_chip_state.cpp", {"shienryu", "vf2"}),
        ("frontend/netplay.cpp", {"ehrgeiz", "shienryu", "vf2"}),
        ("naomi/port/netplay.cpp", {"ikaruga"}),
        ("games/tekken3/src/features.cpp", set()),
        ("launcher/src/front.cpp", set()),
        ("boards/zn/checks/online.sh", set()),
        ("frontend/headless_zn.cpp", set()),
    ):
        # (ST-V games are made with the ZN board's headers beside them, and the other way round: more than these may change, never fewer)
        got = changed(name)
        check(wanted <= got and (wanted or not got) and (name.startswith(("boards", "cpus")) or got == wanted), f"{name} changed: another number for {' '.join(sorted(got)) or 'none'}")
    option = changed("CMakeLists.txt", b"\nadd_compile_options(-ffast-math)\n")
    check(option == {"ehrgeiz", "shienryu", "vf2"}, "another compile option: another number")
    check(changed("CMakeLists.txt", b"\n# words\nproject(other)\n") == set(), "other words in the build file: none")
    # --check, on a program of one file: it reads a header of this repository that no number has, and one of a library made in build/deps
    made = top / "build/app-build"
    for name, text in (
        ("build/deps/mac/include/library.h", ""),
        ("launcher/src/stray.h", ""),
        ("games/ehrgeiz/src/one.cpp", "#include <library.h>\n#include <stray.h>\n"),
        ("build/app-build/build.ninja", "rule cxx\n  command = c++ -I../deps/mac/include -I../../launcher/src -MD -MF $out.d -c $in -o $out\n  depfile = $out.d\n  deps = gcc\n"
         "build one.o: cxx ../../games/ehrgeiz/src/one.cpp\nbuild ehrgeiz: phony one.o\n"),
    ):
        (top / name).parent.mkdir(parents=True, exist_ok=True)
        (top / name).write_text(text)
    subprocess.run(["ninja", "-C", made, "ehrgeiz"], check=True, capture_output=True)
    left = build.left_out("ehrgeiz", top / "work", str(made), build.read_by_compiler(str(made)))
    check(left == ["launcher/src/stray.h"], f"read and not counted: the repository's own header, not a library's in build/deps: {left}")
    (top / "games/ehrgeiz/src/one.cpp").unlink()
    for file in top.rglob("*"):  # (a checkout on Windows may end its lines its own way)
        if file.suffix in (".cpp", ".h", ".c", ".inc", ".cfg", ".txt", ".ipp") and file.is_file():
            file.write_bytes(file.read_bytes().replace(b"\r\n", b"\n").replace(b"\n", b"\r\n"))
    check(numbers() == was, "the same with Windows' line ends")
sys.exit(f"{failed} FAILED" if failed else 0)
