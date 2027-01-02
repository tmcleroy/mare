#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# The code of a game of Kaneko's three-Z80 board translated against the same code interpreted: the same RAM, picture, sound, program counters
# and clocks at every frame of plays by hands no exploring had (SEEDS: player 1 with an even one, player 2 with an odd one; the attract show
# comes first, ATTRACT frames of it), and nearly all of what each of the four processors ran translated (FLOOR, in %). Every play on its own,
# both ways, at the same time (JOBS programs).
#   boards/kaneko/checks/native.sh BUILD_FOLDER GAME ROMS [FRAMES]
#   KEEP="--keep ADDRESS:VALUE ...": for a play that does not end (frontend/headless_kaneko.cpp)
set -eu
if [ "$1" = --one ]; then
    # shellcheck disable=SC2086
    "$2" --game "games/$3/game.cfg" --roms "$4" --frames "$5" --play "$6:${ATTRACT:-6000}" ${KEEP:-} --hash-log "$7/$8-$6.txt" > "$7/$8-$6.log" 2>&1 || { tail -2 "$7/$8-$6.log"; exit 1; }
    exit 0
fi
build=$1 game=$2 roms=$3 frames=${4:-16000}
seeds=${SEEDS:-98 99}
work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
for s in $seeds; do
    echo "$build/mare-kaneko-headless $game $roms $frames $s $work interpreted"
    echo "$build/checks/$game-headless $game $roms $frames $s $work translated"
done | xargs -L 1 -P "${JOBS:-4}" nice "$0" --one
bad=0
for s in $seeds; do
    if [ "$(wc -l < "$work/translated-$s.txt")" -ne "$frames" ]; then echo "native $game $s: stopped early"; bad=1; fi
    if ! cmp -s "$work/interpreted-$s.txt" "$work/translated-$s.txt"; then
        echo "native $game $s: DIFFERS: $(diff "$work/interpreted-$s.txt" "$work/translated-$s.txt" | sed -n '2p;/^>/{p;q;}' | tr '\n' ' ')"; bad=1
    fi
    echo "native $game $s: $frames frames; $(sed -n 's/ % translated.*/ %/p' "$work/translated-$s.log" | tr '\n' ' '); $(sed -n 's/.*: \([0-9]* a second\)/\1/p' "$work/translated-$s.log") (interpreted: $(sed -n 's/.*: \([0-9]* a second\)/\1/p' "$work/interpreted-$s.log"))"
    grep "not known" "$work/translated-$s.log" && bad=1
    sed -n 's/^\(.*\): \([0-9.]*\) % translated.*/\2 \1/p' "$work/translated-$s.log" > "$work/shares"
    [ "$(wc -l < "$work/shares")" -eq 4 ] || { echo "native $game: not four processors in the log"; bad=1; }
    awk -v floor="${FLOOR:-99}" '$1 < floor { print "only " $0 ": tools/explore_kaneko.sh"; bad = 1 } END { exit bad }' "$work/shares" || bad=1
done
exit $bad
