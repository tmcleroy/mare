#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Translates the game's code: runs it a block at a time (the interpreter) to record the blocks it runs, makes C++ of
# them (tools/translate.py) into work/<game>/gen and builds with them.
#   tools/translate.sh ROMS [FRAMES [RUN OPTIONS...]]  (GAME=mvsc2 and B=build by default; RUN OPTIONS go to the run,
#   for example --coin and --press to reach play; FRAMES 0: no run, the list as it is, or with what tools/explore.sh
#   recorded; FOUND=1 the blocks found by following the code too)
# The block list, games/<game>/block_list/, is committed: each block's address, length in instructions and the first
# hex digits of its code's SHA-256, no code. What is recorded (work/<game>/blocks-*.txt: this run's, explore's, and
# those of a work folder from before the list was kept) is added to it. The code itself is read from the player's set
# (naomi-headless --block-code: RAM as the set fills it, each block taken only if its hash matches) into
# work/<game>/blocks.txt, which translate.py reads: derived from the game, never committed.
set -e
cd "$(dirname "$0")/.."
ROMS=${1:?usage: tools/translate.sh ROMS [FRAMES]}
FRAMES=${2:-3000}
shift; [ $# -gt 0 ] && shift
GAME=${GAME:-mvsc2}
B=${B:-build/$GAME}
LIST=games/$GAME/block_list
CFG=games/$GAME/game.cfg
mkdir -p work/$GAME
cmake -S . -B $B -G Ninja -DGAME=$GAME >/dev/null
ninja -C $B naomi-headless >/dev/null
if [ "$FRAMES" != 0 ]; then
    ./$B/naomi-headless --game $CFG --roms "$ROMS" --frames "$FRAMES" --cpu blocks \
        --record-blocks work/$GAME/blocks-$FRAMES.txt "$@" 2>&1 | tail -1
fi
recorded=$(ls -d work/$GAME/blocks-*.txt 2>/dev/null || true)
if [ -n "$recorded" ]; then
    # shellcheck disable=SC2086
    python3 tools/merge_blocks.py $LIST $recorded
fi
status=0
./$B/naomi-headless --game $CFG --roms "$ROMS" --block-code $LIST work/$GAME/blocks.txt 2> work/$GAME/block-code.log \
    || status=$?
grep -E '^block code: [0-9]+ (of|not)' work/$GAME/block-code.log || true
case $status in
0) [ -z "$recorded" ] || rm -rf $recorded ;;
# (some not found in RAM: the recordings are kept, and translated beside the rest)
3) echo "translate: the recordings are kept (work/$GAME/blocks-*.txt)" ;;
*) cat work/$GAME/block-code.log; exit 1 ;;
esac
# shellcheck disable=SC2086
# (the recordings with code: explore.sh's list, a folder, has none and was merged above)
python3 tools/translate.py ${FOUND:+--found} work/$GAME/gen work/$GAME/blocks.txt $(find work/$GAME -maxdepth 1 -type f -name 'blocks-*.txt' | sort)
B=$B tools/translate_sound.sh $GAME "$ROMS"
cmake -S . -B $B -G Ninja -DGAME=$GAME >/dev/null
ninja -C $B
