#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# The game's code translated (docs/RECOMPILER.md) against the same code interpreted: the same RAM, video memory, sound, program
# counter and clock at every frame, through the start-up and a play by hands tools/explore.sh has not seen (seed 99); and nearly all of
# the time spent in translated code (FLOOR, in % of the clocks).
#   boards/zn/checks/native.sh BUILD_FOLDER GAME ROMS [FRAMES]
set -eu
build=$1 game=$2 roms=$3
if grep -q '^board = stv' "games/$game/game.cfg"; then exec boards/stv/checks/native.sh "$@"; fi
coin=$(sed -n 's/^check_coin = //p' "games/$game/game.cfg"); coin=${coin:-900}
frames=${4:-$((coin + 3000))}
MARE_CLOCK=1798000000; export MARE_CLOCK
work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
run() {
    "$1" --game "games/$game/game.cfg" --roms "$roms" --frames "$frames" --play "${SEED:-99}:$((coin - 40))" --time "$coin" --hash-log "$work/$2.txt" > "$work/$2.log" 2>&1 ||
        { cat "$work/$2.log"; return 1; }
}
run "$build/mare-zn-headless" interpreted & a=$!
run "$build/checks/$game-headless" translated & b=$!
wait $a; wait $b
[ -s "$work/translated.txt" ] || { echo "native $game: nothing logged"; exit 1; }
if ! cmp -s "$work/interpreted.txt" "$work/translated.txt"; then
    echo "native $game: DIFFERS: $(diff "$work/interpreted.txt" "$work/translated.txt" | sed -n '2p;/^>/{p;q;}' | tr '\n' ' ')"
    exit 1
fi
share=$(sed -n 's/^clocks: \([0-9.]*\) % translated.*/\1/p' "$work/translated.log")
sound=$(sed -n 's/^sound clocks: \([0-9.]*\) % translated.*/\1/p' "$work/translated.log")
effects=$(sed -n 's/^effects: \([0-9.]*\) % .*/\1/p' "$work/translated.log")
own="no sound processor of its own"; [ -z "$sound" ] || own="its sound processor $sound % translated"
ms() { sed -n 's/^a frame: \(.*\); kept.*/\1/p' "$work/$1.log"; }
echo "native $game: the same at $(wc -l < "$work/translated.txt" | tr -d ' ') frames; $(sed -n 's/^clocks: //p' "$work/translated.log"); $own${effects:+, its effects chip $effects %}; a frame $(ms translated) (interpreted: $(ms interpreted))"
awk "BEGIN { exit !($share >= ${FLOOR:-99}) }" || { echo "native $game: only $share % of its time is in translated code: tools/explore.sh"; exit 1; }
if [ -n "$sound" ] && ! awk "BEGIN { exit !($sound >= ${FLOOR:-99}) }"; then
    echo "native $game: only $sound % of its sound processor's time is in translated code: tools/explore.sh"; exit 1
fi
if [ -n "$effects" ] && ! awk "BEGIN { exit !($effects >= ${FLOOR:-99}) }"; then
    echo "native $game: only $effects % of its effects chip's instructions are translated: tools/explore.sh"; exit 1
fi
