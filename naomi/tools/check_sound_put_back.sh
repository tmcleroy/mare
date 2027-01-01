#!/bin/zsh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
#
# The sound is the same whatever puts the board back to an earlier moment, every sample of it (machine/sound_beside.h; the hand-over by
# itself, many thousand times: tests/sound_beside_test.cpp). The same play, in turn against a plain run:
#   - online play's rollback, every frame gone back over (naomi-headless --rollback-test): sound RAM, the sound chip whole and the samples
#   - Run-ahead at 3 frames, then Draw at once, each with Early frame and Rewind on, and rewound for a while in both runs: how many samples
#     each frame has, and what they are
#
#   GAME=<id> tools/check_sound_put_back.sh ROMS [FRAMES]   (after `make GAME=<id>`; two hidden windows at once, in real time;
#                 PRESS="--press F:N:MASK ... or --state-in FILE"; BACK=2: how many frames online's goes back; KEEP=1 keeps the logs)
GAME=${GAME:?GAME=<id>}
ROMS=${1:?usage: GAME=<id> tools/check_sound_put_back.sh ROMS [FRAMES]}
FRAMES=${2:-3600}
BACK=${BACK:-2}
B=${B:-build/$GAME}
OUT=$(mktemp -d)
trap '[ -n "$KEEP" ] && echo "logs: $OUT" || rm -rf $OUT' EXIT
bad=0
compare() { # WHAT A B
    local a=$(wc -l < $2) b=$(wc -l < $3)
    if [ $a -lt $((FRAMES * 9 / 10)) ] || [ $a -ne $b ]; then
        echo "FAILED: $GAME: $1: $a and $b frames logged"; bad=1
    elif ! cmp -s $2 $3; then
        echo "FAILED: $GAME: $1: the sound of $(diff $2 $3 | grep -c '^<') of $a frames differs, first: $(diff $2 $3 | grep '^[<>]' | head -n 2 | tr '\n' ' ')"; bad=1
    else
        echo "ok: $GAME: $1: the sound of $a frames the same"
    fi
}
for n in 0 1; do
    again=(); [ $n = 1 ] && again=(--rollback-test $BACK)
    $B/naomi-headless --game games/$GAME/game.cfg --roms $ROMS --no-draw --frames $FRAMES --random 99:600 --features free_play $again --sound-hash $OUT/online$n > $OUT/online$n.log 2>&1 &
done
wait
compare "online play's rollback, $BACK frames back at every frame" $OUT/online0 $OUT/online1
play() { # NAME FEATURES
    NAOMICOMP_HIDDEN_WINDOW=1 NAOMICOMP_KEEP_CHOICES=1 NAOMICOMP_AHEAD_LOG=1 NAOMICOMP_SOUND_LOG=$OUT/$1 $B/$GAME --game games/$GAME/game.cfg --roms $ROMS --mute \
        --settings $OUT/$1.ini --saves $OUT/saves-$1 --features free_play,resolution=0,picture_by=2,rewind,$2 ${=PRESS} --rewind-at $((FRAMES / 2)):150 --frames $FRAMES > $OUT/$1.log 2>&1
}
play plain -run_ahead,-one_frame_less,-draw_at_once,-early_frame &
play ahead run_ahead=4,-one_frame_less,-draw_at_once,early_frame &
wait
play once -run_ahead,-one_frame_less,draw_at_once,early_frame
compare "Run-ahead at 3 frames, Rewind and Early frame" $OUT/plain $OUT/ahead
compare "Draw at once, Rewind and Early frame" $OUT/plain $OUT/once
ran=$(grep -o "3 ahead [0-9]*" $OUT/ahead.log | awk '{print $3}')
[ "${ran:-0}" -ge $((FRAMES / 2)) ] || { echo "FAILED: $GAME: only ${ran:-0} frames were shown 3 ahead: Run-ahead was not checked"; bad=1; }
exit $bad
