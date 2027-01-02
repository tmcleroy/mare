#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# A game of Kaneko's three-Z80 board, its code found and translated to C++ (docs/KANEKO.md), as explore.sh does a ZN game's:
# work/<id>/found-<name>.* are what each play found, kept and added to; the translators write work/<id>/native.
# games/<id>/plays.txt adds plays of the game's own: a line each, a name and the headless runner's options.
# Where the game's translated program is built already (BUILD_FOLDER/checks/<id>-headless), it plays: only what it lacks is then found.
#   tools/explore_kaneko.sh BUILD_FOLDER ROMS GAME      (SEEDS="1 2 3 4 5 6", PLAY=<frames>, JOBS=4, PLAYS="<names>": those only)
set -eu
if [ "$1" = --one ]; then
    program=$2 roms=$3 game=$4 name=$5
    case $name in
    s[0-9]*) options="--frames $((PLAY + 900)) --play ${name#s}:900" ;;
    *) options=$(sed -n "s/^$name //p" "games/$game/plays.txt") ;;
    esac
    old=$(mktemp -d); trap 'rm -rf "$old"' EXIT
    for end in main sub sound mcu; do [ ! -f "work/$game/found-$name.$end" ] || mv "work/$game/found-$name.$end" "$old/"; done
    # shellcheck disable=SC2086
    "$program" --game "games/$game/game.cfg" --roms "$roms" --no-picture $options --explore "work/$game/found-$name" > "work/$game/explore-$name.log" 2>&1 ||
        { echo "$game $name: $(tail -1 "work/$game/explore-$name.log")"; exit 1; }
    for end in main sub sound mcu; do
        [ ! -f "$old/found-$name.$end" ] || sort -u -o "work/$game/found-$name.$end" "work/$game/found-$name.$end" "$old/found-$name.$end"
    done
    exit 0
fi
build=$1 roms=$2 game=$3
PLAY=${PLAY:-20000}; export PLAY
mkdir -p "work/$game/native"
program=$build/checks/$game-headless; [ -x "$program" ] || program=$build/mare-kaneko-headless
names=${PLAYS-$(for s in ${SEEDS-1 2 3 4 5 6}; do echo "s$s"; done; [ ! -f "games/$game/plays.txt" ] || sed -n 's/^\([a-z][a-z0-9]*\) .*/\1/p' "games/$game/plays.txt")}
printf '%s\n' $names | xargs -n 1 -P "${JOBS:-4}" nice "$0" --one "$program" "$roms" "$game"
"$build/mare-kaneko-headless" --game "games/$game/game.cfg" --roms "$roms" --frames 0 --programs "work/$game/rom" > /dev/null
for one in main:kMainProgram sub:kSubProgram sound:kSoundProgram; do
    python3 translators/z80/banked.py "work/$game/rom.${one%%:*}" native.h "mare::kaneko::${one#*:}" "work/$game/native/${one%%:*}.cpp" "work/$game"/found-*."${one%%:*}"
done
python3 translators/mcs51/walk.py "work/$game/rom.mcu" "work/$game/all.mcs51" "work/$game"/found-*.mcu
python3 translators/ops/translate.py "work/$game/all.mcs51" "work/$game/native/mcu.cpp"
rm -f "work/$game"/rom.*
