#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# The small package beside a full one: the same launcher, shaders and papers and no game's program, which the launcher installs one at a
# time out of the full package (docs/UPDATES.md). The release's own scripts call this; nothing is compiled.
#   tools/release/starter.sh FOLDER OUT PLATFORM VERSION        (FOLDER: the full MARE.app or MARE/, as packed)
# Into OUT: MARE-starter-<system>.zip or .tar.gz. On the Mac update-macos-starter.txt too: a Mac app's signature lists every file in it, so an app
# with no game has one of its own, and its launcher file is another. Elsewhere the files are the full package's, and so is the list.
set -eu
here=$(cd "$(dirname "$0")/../.." && pwd)
full=${1%/} out=$2 platform=$3 version=$4
fail() { echo "error: $*" >&2; exit 1; }
case $platform in
    macos) archive=MARE-starter-macOS.zip programs=Contents/MacOS exe="" ;;
    linux-*) archive=MARE-starter-$platform.tar.gz programs=. exe="" ;;
    windows-x64) archive=MARE-starter-$platform.zip programs=. exe=.exe ;;
    *) fail "no starter for $platform" ;;
esac
[ -f "$full/$programs/mare-launcher$exe" ] || fail "no launcher in $full"
work=$(mktemp -d "${TMPDIR:-/tmp}/mare-starter.XXXXXX")
trap 'rm -rf "$work"' EXIT
top=$work/$(basename "$full")
mkdir "$top"
# (everything but the games' programs, which are never copied: with all of them it is 2 GB)
python3 - "$here" "$full" "$top" "$programs" "$exe" << 'END'
import pathlib, shutil, sys
here, full, top, programs, exe = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2]), sys.argv[3], sys.argv[4], sys.argv[5]
games = {cfg.parent.name + exe for folder in ("games", "naomi/games") for cfg in (here / folder).glob("*/game.cfg")}
shutil.copytree(full, top, symlinks=True, dirs_exist_ok=True, ignore=lambda folder, names: games & set(names) if pathlib.Path(folder) == full / programs else set())
END
if [ $platform = macos ]; then
    codesign --force -s - "$top"
    codesign --verify --deep --strict "$top" || fail "the starter's signature does not hold"
fi
left=$(cd "$top/$programs" && for cfg in "$here"/games/*/game.cfg "$here"/naomi/games/*/game.cfg; do id=$(basename "$(dirname "$cfg")"); [ ! -e "$id$exe" ] || echo "$id"; done)
[ -z "$left" ] || fail "games left in the starter: $left"
mkdir -p "$out" "$work/out"
python3 "$here/recomp-common/launcher/make_update.py" "$top" "$work/out/$archive" --platform "$platform" --version "$version"
mv "$work/out/$archive" "$out/$archive"
[ $platform != macos ] || mv "$work/out/update-macos.txt" "$out/update-macos-starter.txt"
