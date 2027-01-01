#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# An ST-V game's own code, found and translated to C++, as tools/explore.sh does for the PlayStation boards (which calls this):
# played by itself, by several hands that press at random and by none (its attract mode), what of its programs runs is noted
# (work/<id>/found-<seed>.txt), then translators/sh2/translate.py and translators/m68k/translate.py write
# work/<id>/native/*.cpp.
# A game may name plays of its own in game.cfg, for what random hands do not reach (each stage's own program, say): lines of
#   explore_route = NAME SEED FRAMES [ARGUMENTS of frontend/headless_stv.cpp...]
# A route whose name begins with `whole` (the game from start to finish: too long for the interpreter) is played once the rest is
# translated, on the translated program (<id>-misses), which notes only what it still has to interpret; then all is translated again.
#   tools/explore_stv.sh BUILD_FOLDER ROMS GAME      (SEEDS="1 2 3 4 5 6", PLAY=<frames after the first coin>, JOBS=4,
#                                                     ROUTES="NAME NAME" for some of the game's own, ROUTES= for none)
# Everything it writes is made from the game: it stays in work/, never in the repository.
set -eu
if [ "$1" = --one ]; then
    build=$2 roms=$3 game=${4%:*} seed=${4#*:}
    coin=$(sed -n 's/^check_coin = //p' "games/$game/game.cfg"); coin=${coin:-900}
    MARE_CLOCK=1798000000; export MARE_CLOCK
    to=work/$game/found-$seed.txt
    route=$(sed -n "s/^explore_route = $seed //p" "games/$game/game.cfg")
    if [ -n "$route" ]; then
        set -- $route
        hand=$1 frames=$2; shift 2
        set -- --play "$hand:$((coin - 40))" "$@"
    else
        frames=$((coin + PLAY))
        set -- --play "$seed:$((coin - 40))"
        [ "$seed" != 0 ] || set --
    fi
    case $seed in whole*) program=$build/checks/$game-misses ;; *) program=$build/mare-stv-explore ;; esac
    nice "$program" --game "games/$game/game.cfg" --roms "$roms" --frames "$frames" "$@" --explore "$to.new" > "work/$game/explore-$seed.log" 2>&1 ||
        { echo "$game $seed: $(tail -1 "work/$game/explore-$seed.log")"; exit 1; }
    mv "$to.new" "$to"; mv "$to.new.sound" "$to.sound"
    exit 0
fi
build=$1 roms=$2 game=$3
PLAY=${PLAY:-5000}; export PLAY
mkdir -p "work/$game"
"$build/mare-stv-explore" --opcodes "work/$game/opcodes.txt"
routes=$(sed -n 's/^explore_route = \([^ ]*\) .*/\1/p' "games/$game/game.cfg")
play() { for seed in "$@"; do echo "$game:$seed"; done | xargs -n 1 -P "${JOBS:-4}" "$0" --one "$build" "$roms"; }
translate() {
    echo "$game: $(python3 translators/sh2/translate.py "work/$game/opcodes.txt" "work/$game"/found-*.txt "work/$game/native")"
    echo "$game: $(python3 translators/m68k/translate.py "work/$game"/found-*.txt.sound "work/$game/native/sound.cpp")"
}
first='' whole=''
for route in ${ROUTES-$routes}; do
    case $route in whole*) whole="$whole $route" ;; *) first="$first $route" ;; esac
done
seeds="${SEEDS-0 1 2 3 4 5 6}$first"
if [ -n "${seeds# }" ]; then
    play $seeds
    translate
fi
if [ -n "$whole" ]; then
    cmake "$build" > "work/$game/misses.log" && cmake --build "$build" -j "${JOBS:-4}" --target "$game-misses" >> "work/$game/misses.log" || { tail -5 "work/$game/misses.log"; exit 1; }
    play $whole
    translate
fi
