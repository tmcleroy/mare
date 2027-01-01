#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# A Model 2 game's code translated against the same code interpreted: the same work RAM, display list, sound, picture and clock at every frame
# of plays by hands no exploring had (SEEDS, one player and two), and nearly all of what each of the three processors ran translated
# (FLOOR, in %). Every play on its own, both ways, at the same time (JOBS programs).
#   boards/model2/checks/native.sh BUILD_FOLDER GAME ROMS [FRAMES]
set -eu
if [ "$1" = --one ]; then
    "$2" --game "games/$3/game.cfg" --roms "$4" --frames "$5" --play "$6:900" --hash-log "$7/$8-$6.txt" > "$7/$8-$6.log" 2>&1 || { tail -2 "$7/$8-$6.log"; exit 1; }
    exit 0
fi
build=$1 game=$2 roms=$3 frames=${4:-4000}
seeds=${SEEDS:-98 99}
work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
for s in $seeds; do
    echo "$build/mare-model2-headless $game $roms $frames $s $work interpreted"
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
    [ "$(wc -l < "$work/shares")" -eq 3 ] || { echo "native $game: not three processors in the log"; bad=1; }
    awk -v floor="${FLOOR:-99}" '$1 < floor { print "only " $0 ": tools/explore_model2.sh"; bad = 1 } END { exit bad }' "$work/shares" || bad=1
done
exit $bad
