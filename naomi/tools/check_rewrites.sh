#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# The gate for the rewrites (docs/READABLE.md), over the game's standard recipe and a random training session
# (random play, where the game has no training):
#   - with the rewrites and without (NAOMICOMP_REWRITES=0, the game's code everywhere) the frame hashes are the same;
#   - each rewrite checked against the game's code at every call (NAOMICOMP_REWRITE_CHECK=1) differs nowhere.
#   tools/check_rewrites.sh ROMS [SEED [FRAMES]]   (ROMS: the folder with <game>.zip or .7z; GAME=mvsc2 and B=build/$GAME by
#   default; SEED and FRAMES the training session's, 11 and 8000 by default)
set -e
# (the rewrites run with the old count of cycles only: docs/READABLE.md)
export NAOMICOMP_CPU_FIXED=1
cd "$(dirname "$0")/.."
ROMS=${1:?usage: tools/check_rewrites.sh ROMS [SEED [FRAMES]]}
SEED=${2:-11}
FRAMES=${3:-8000}
GAME=${GAME:-mvsc2}
B=${B:-build/$GAME}
OUT=work/$GAME/check
mkdir -p $OUT
ninja -C $B naomi-headless >/dev/null
SET=$ROMS/$GAME.zip; [ -e "$SET" ] || SET=$ROMS/$GAME.7z   # (a set kept as .7z too)
RUN="nice -n 20 ./$B/naomi-headless --game games/$GAME/game.cfg --roms $SET"
# The standard recipes: coins, Start and the first choices into the first fight
if [ "$GAME" = mvsc2 ]; then
    RECIPE="--frames 3800 --coin 2300 --press 2450:10:8000"
    for F in $(seq 2600 90 3700); do RECIPE="$RECIPE --press $F:6:0200"; done
else
    RECIPE="--frames 3600 --coin 1700 --coin 1750 --press 1900:8:8000"
    for F in $(seq 2100 60 3500); do RECIPE="$RECIPE --press $F:6:0200"; done
fi
SESSION="--training --random $SEED:1500:3 --frames $FRAMES"
# (a game with no training sessions: random play from a coin and Start on)
if $RUN --training --frames 1 2>&1 | grep -q 'no training sessions'; then
    SESSION="--coin 1400 --coin 1450 --random $SEED:1500:3 --frames $FRAMES"
fi
status=0
for what in recipe session; do
    if [ $what = recipe ]; then ARGS=$RECIPE; else ARGS=$SESSION; fi
    $RUN $ARGS --frame-hash > $OUT/rw-$what-on.txt 2>/dev/null &
    NAOMICOMP_REWRITES=0 $RUN $ARGS --frame-hash > $OUT/rw-$what-off.txt 2>/dev/null &
    NAOMICOMP_REWRITE_CHECK=1 $RUN $ARGS > /dev/null 2> $OUT/rw-$what-check.log
    wait
    if cmp -s $OUT/rw-$what-on.txt $OUT/rw-$what-off.txt; then
        echo "check_rewrites: $what: frame hashes the same with the rewrites and without ($(wc -l < $OUT/rw-$what-on.txt | tr -d ' ') frames)"
    else
        echo "check_rewrites: $what: frame hashes DIFFERENT with the rewrites, first at:"
        paste $OUT/rw-$what-off.txt $OUT/rw-$what-on.txt | awk '$3!=$6{print "frame " $2; exit}'
        status=1
    fi
    grep '^rewrite .*calls' $OUT/rw-$what-check.log | sed "s/^/check_rewrites: $what: /"
    if grep -q 'differs:\|DIFFER' $OUT/rw-$what-check.log || grep '^rewrite .*calls' $OUT/rw-$what-check.log | grep -qv ' 0 differ'; then
        echo "check_rewrites: $what: DIFFERENCES (in $OUT/rw-$what-check.log)"
        status=1
    fi
done
exit $status
