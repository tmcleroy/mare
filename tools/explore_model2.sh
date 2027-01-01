#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# A Model 2 game's code, found and translated to C++ (docs/MODEL2.md), as explore.sh does a ZN game's: work/<id>/found-<seed>.* are
# what each play found, kept and added to; the translators write work/<id>/native and work/<id>/sound.
# games/<id>/plays.txt adds plays of the game's own: a line each, a name and the headless runner's options.
#   tools/explore_model2.sh BUILD_FOLDER ROMS GAME      (SEEDS="1 2 3 4 5 6 7 8", PLAY=<frames>, JOBS=3, PLAYS="<names>": those only)
set -eu
if [ "$1" = --one ]; then
    build=$2 roms=$3 game=$4 seed=$5
    "$build/mare-model2-explore" --game "games/$game/game.cfg" --roms "$roms" --no-picture --frames $((PLAY + 900)) --play "$seed:900" --explore "work/$game/found-$seed" > "work/$game/explore-$seed.log" 2>&1 ||
        { echo "$game $seed: $(tail -1 "work/$game/explore-$seed.log")"; exit 1; }
    exit 0
fi
if [ "$1" = --play ]; then
    build=$2 roms=$3 game=$4 name=$5
    # shellcheck disable=SC2046
    "$build/mare-model2-explore" --game "games/$game/game.cfg" --roms "$roms" --no-picture $(sed -n "s/^$name //p" "games/$game/plays.txt") ${SHOTS:+--shots "$SHOTS/$name-"} --explore "work/$game/found-$name" > "work/$game/explore-$name.log" 2>&1 ||
        { echo "$game $name: $(tail -1 "work/$game/explore-$name.log")"; exit 1; }
    exit 0
fi
build=$1 roms=$2 game=$3
PLAY=${PLAY:-6000}; export PLAY
mkdir -p "work/$game/native" "work/$game/sound"
printf '%s\n' ${SEEDS-1 2 3 4 5 6 7 8} | xargs -n 1 -P "${JOBS:-3}" nice "$0" --one "$build" "$roms" "$game"
if [ -f "games/$game/plays.txt" ]; then
    printf '%s\n' ${PLAYS-$(sed -n 's/^\([a-z0-9]*\) .*/\1/p' "games/$game/plays.txt")} | xargs -n 1 -P "${JOBS:-3}" nice "$0" --play "$build" "$roms" "$game"
fi
python3 translators/i960/translate.py "work/$game"/found-*.i960 "work/$game/native"
python3 translators/mb86233/translate.py "work/$game"/found-*.tgp "work/$game/native"
python3 translators/ops/translate.py "work/$game"/found-*.m68k "work/$game/sound/m68k.cpp"
