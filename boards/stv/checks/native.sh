#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# An ST-V game's code translated against the same code interpreted: the same RAM, picture, sound, program counters and clock at every
# frame of its attract mode and of a play by hands tools/explore_stv.sh has not seen (seed 99); and nearly all of each CPU's
# instructions translated (FLOOR, in %). Extra arguments go to both runs, in place of that play.
#   boards/stv/checks/native.sh BUILD_FOLDER GAME ROMS [FRAMES [ARGUMENTS...]]
set -eu
build=$1 game=$2 roms=$3
coin=$(sed -n 's/^check_coin = //p' "games/$game/game.cfg"); coin=${coin:-900}
frames=${4:-$((coin + 2000))}
[ $# -lt 4 ] || shift; shift 3
MARE_CLOCK=1798000000; export MARE_CLOCK
work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
run() {
    program=$1 log=$work/$2; shift 2
    "$program" --game "games/$game/game.cfg" --roms "$roms" --frames "$frames" "$@" --hash-log "$log.txt" > "$log.log" 2>&1 || { cat "$log.log"; return 1; }
}
bad=0
compare() {
    name=$1; shift
    run "$build/mare-stv-headless" "$name-i" "$@" & a=$!
    run "$build/checks/$game-headless" "$name-t" "$@" & b=$!
    wait $a; wait $b
    [ -s "$work/$name-t.txt" ] || { echo "native $game: nothing logged"; return 1; }
    if ! cmp -s "$work/$name-i.txt" "$work/$name-t.txt"; then
        echo "native $game, $name: DIFFERS: $(diff "$work/$name-i.txt" "$work/$name-t.txt" | sed -n '2p;/^>/{p;q;}' | tr '\n' ' ')"
        return 1
    fi
    echo "native $game, $name: the same at $(wc -l < "$work/$name-t.txt" | tr -d ' ') frames; $(sed -n 's/^\([a-z]* CPU\): \([0-9.]* %\) translated.*/\1 \2/p' "$work/$name-t.log" | tr '\n' ',' | sed 's/,$//;s/,/, /g') translated"
    sed -n 's/^[a-z]* CPU: \([0-9.]*\) %.*/\1/p' "$work/$name-t.log" | awk "\$1 < ${FLOOR:-99} { bad = 1 } END { exit bad }" || { echo "native $game, $name: not enough of it is in translated code: make explore GAME=$game"; return 1; }
}
if [ $# -gt 0 ]; then
    compare "as told" "$@" || bad=1
else
    compare "attract mode" || bad=1
    compare "play" --play "${SEED:-99}:$((coin - 40))" || bad=1
fi
exit $bad
