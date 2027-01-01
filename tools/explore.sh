#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# A game's own code, found and translated to C++ (docs/RECOMPILER.md): it is played by itself, by several hands that press at random,
# and what of its program runs is noted (work/<id>/found-<seed>.txt; what is there already is kept and added to); then
# translators/r3000/translate.py writes work/<id>/native/*.cpp, which CMake puts into the game's programs.
#   tools/explore.sh BUILD_FOLDER ROMS GAME...      (SEEDS="1 2 3 4 5 6 7 8"; empty: only translate what is noted; PLAY=<frames after the first coin>, JOBS=4)
# Everything it writes is made from the game: it stays in work/, never in the repository.
set -eu
if [ "$1" = --one ]; then
    build=$2 roms=$3 game=${4%:*} seed=${4#*:}
    coin=$(sed -n 's/^check_coin = //p' "games/$game/game.cfg"); coin=${coin:-900}
    MARE_CLOCK=1798000000; export MARE_CLOCK
    to=work/$game/found-$seed.txt
    "$build/mare-zn-explore" --game "games/$game/game.cfg" --roms "$roms" --frames $((coin + PLAY)) --play "$seed:$((coin - 40))" --explore "$to.new" > "work/$game/explore-$seed.log" 2>&1 ||
        { echo "$game $seed: $(tail -1 "work/$game/explore-$seed.log")"; exit 1; }
    for part in "" .z80 .z80.bin .mn10200 .h8 .c76 .m68k .tms; do [ ! -e "$to.new$part" ] || mv "$to.new$part" "$to$part"; done
    exit 0
fi
build=$1 roms=$2; shift 2
PLAY=${PLAY:-6000}; export PLAY
zn=
for game in "$@"; do # (an ST-V game: the same, with its own finder and translators)
    if grep -q '^board = stv' "games/$game/game.cfg"; then tools/explore_stv.sh "$build" "${STV_ROMS:-../stv-roms}" "$game"; else zn="$zn $game"; fi
done
[ -n "$zn" ] || exit 0
set -- $zn
for game in "$@"; do
    mkdir -p "work/$game"
    for seed in ${SEEDS-1 2 3 4 5 6 7 8}; do echo "$game:$seed"; done
done | xargs -r -n 1 -P "${JOBS:-4}" "$0" --one "$build" "$roms"
for game in "$@"; do
    # (what the game loads over itself, all of it, from its ROMs: a play meets only some)
    ! grep -q '^code_parts = ' "games/$game/game.cfg" || python3 translators/r3000/modules.py "games/$game/game.cfg" "$roms" "work/$game/found-parts.txt"
    echo "$game: $(python3 translators/r3000/translate.py "work/$game"/found-*.txt "work/$game/native")"
    set -- "work/$game"/found-*.txt.z80 # (a sound board's Z80: translators/z80)
    if [ -e "$1" ]; then
        mkdir -p "work/$game/sound"
        sort -u "$@" > "work/$game/z80.txt"
        echo "$game: $(python3 translators/z80/translate.py "$1.bin" "work/$game/z80.txt" "work/$game/sound/z80.cpp")"
    fi
    set -- "work/$game"/found-*.txt.tms # (the effects chip's)
    if [ -e "$1" ]; then
        mkdir -p "work/$game/sound"
        echo "$game: $(python3 translators/tms57002/translate.py "$@" "work/$game/sound/tms57002.cpp")"
    fi
    for cpu in mn10200 h8 c76 m68k; do # (the others': translators/ops)
        set -- "work/$game"/found-*.txt.$cpu
        [ -e "$1" ] || continue
        mkdir -p "work/$game/sound"
        echo "$game: $(python3 translators/ops/translate.py "$@" "work/$game/sound/$cpu.cpp")"
    done
done
