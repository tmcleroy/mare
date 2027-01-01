#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# The gate for the translation: the same frames run a block at a time by the interpreter and by the translated code
# must leave RAM, the registers and the cycle count the same at the end of every frame.
#   tools/check.sh ROMS [FRAMES [RUN OPTIONS...]]  (RUN OPTIONS go to both runs: --coin, --press, --training,
#   --random... to check play)
set -e
cd "$(dirname "$0")/.."
ROMS=${1:?usage: tools/check.sh ROMS [FRAMES]}
FRAMES=${2:-1600}
shift; [ $# -gt 0 ] && shift
GAME=${GAME:-mvsc2}
B=${B:-build/$GAME}
OUT=work/$GAME/check
mkdir -p $OUT
ninja -C $B naomi-headless >/dev/null
./$B/naomi-headless --game games/$GAME/game.cfg --roms "$ROMS" --frames "$FRAMES" --cpu native --frame-hash "$@" > $OUT/native.txt 2>$OUT/native.log &
./$B/naomi-headless --game games/$GAME/game.cfg --roms "$ROMS" --frames "$FRAMES" --cpu blocks --frame-hash "$@" > $OUT/blocks.txt 2>$OUT/blocks.log
wait
if cmp -s $OUT/native.txt $OUT/blocks.txt; then
    echo "check: $FRAMES frames the same ($(grep '^blocks:' $OUT/native.log))"
else
    echo "check: DIFFERENT, first at:"
    paste $OUT/blocks.txt $OUT/native.txt | awk '$3!=$6{print "frame " $2; exit}'
    exit 1
fi
