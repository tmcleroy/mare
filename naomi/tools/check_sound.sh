#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# The gate for a sound driver's translation: the same frames with the driver interpreted and translated must leave sound
# RAM, the AICA (registers, voices, effects, timers), its ARM (registers, clock) and the samples the same at the end of
# every frame, and FLOOR % of the ARM's instructions must have run translated.
#   GAME=<id> tools/check_sound.sh ROMS [FRAMES [RUN OPTIONS...]]   (B: the build, build/<id>; FLOOR=99.9; OUT=folder)
# What the interpreter still did is written to $OUT/left.txt ("address word": sound_seeds.txt's form).
set -eu
cd "$(dirname "$0")/.."
ROMS=${1:?usage: GAME=<id> tools/check_sound.sh ROMS [FRAMES]}
FRAMES=${2:-2700}
# A game of the C++ sound driver (sound_driver = c++ HASH): the C++ is checked beside the ARM; then its ARM program twice, doing everything and as the
# C++ driver uses it, handed work back (every 50th task, by force) and stopped where the C++ goes on
if [ -z "${CHECKED_AS:-}" ] && grep -q '^sound_driver = c++' "games/$GAME/game.cfg"; then
    o=${OUT:-work/$GAME/check-sound}
    # (first the C++ itself, each piece of work beside the ARM's: none may differ but those it leaves to the ARM)
    mkdir -p "$o"; shift; [ $# -eq 0 ] || shift
    [ $# -gt 0 ] || set -- --coin 500 --coin 520 --press 600:8:8000 --press 900:8:8000 --random 99:1000
    NAOMICOMP_SOUND_SHADOW=1 "${B:-build/$GAME}/naomi-headless" --game "games/$GAME/game.cfg" --roms "$ROMS" --frames "$FRAMES" --no-draw "$@" > "$o/shadow.log" 2>&1 ||
        { echo "$GAME: A RUN FAILED: $(tail -1 "$o/shadow.log")"; exit 1; }
    line=$(grep '^sound shadow: .* compared' "$o/shadow.log" | tail -1)
    case $line in
    "") echo "$GAME: the C++ driver was not checked (did the game start its driver?)"; exit 1 ;;
    "sound shadow: 0 pieces"*) echo "$GAME: the C++ driver did nothing"; exit 1 ;;
    *", 0 differed"*) echo "$GAME, the C++ beside the ARM: $FRAMES frames, ${line#sound shadow: }" ;;
    *) echo "$GAME: the C++ DIFFERS from the ARM: $line"; exit 1 ;;
    esac
    set -- "$ROMS" "$FRAMES" "$@"
    echo "$GAME, the ARM alone:"; CHECKED_AS=arm NAOMICOMP_SOUND_ARM=1 OUT="$o/arm" sh tools/check_sound.sh "$@"
    echo "$GAME, every 50th task handed to the ARM:"
    CHECKED_AS=handback NAOMICOMP_SOUND_HANDBACK_EVERY=50 OUT="$o/handback" sh tools/check_sound.sh "$@"
    exit 0
fi
shift; [ $# -eq 0 ] || shift
[ $# -gt 0 ] || set -- --coin 500 --coin 520 --press 600:8:8000 --press 900:8:8000 --random 99:1000
OUT=${OUT:-work/$GAME/check-sound}
mkdir -p "$OUT"
both() { how=$1; shift; "${B:-build/$GAME}/naomi-headless" --game "games/$GAME/game.cfg" --roms "$ROMS" --frames "$FRAMES" --no-draw --sound-hash "$OUT/$how.txt" "$@" > "$OUT/$how.log" 2>&1; }
NAOMICOMP_ARM_INTERPRET=1 both interpreted "$@" &
other=$!
ok=yes
NAOMICOMP_ARM_RECORD=$OUT/left.txt both translated "$@" || ok=no
wait $other || ok=no
[ $ok = yes ] || { echo "$GAME: A RUN FAILED: $(tail -1 "$OUT/translated.log") / $(tail -1 "$OUT/interpreted.log")"; exit 1; }
if ! cmp -s "$OUT/interpreted.txt" "$OUT/translated.txt"; then
    echo "$GAME: DIFFERS, first at frame $(diff "$OUT/interpreted.txt" "$OUT/translated.txt" | awk '/^[<>]/ {print $2; exit}')"
    exit 1
fi
share=$(sed -n 's/^sound ARM: .*(\([0-9.]*\) % translated).*/\1/p' "$OUT/translated.log")
echo "$GAME: $FRAMES frames the same ($(awk '{print $NF}' "$OUT/translated.txt" | sort -u | wc -l | tr -d ' ') different frames of sound), ${share:-no} % of the ARM's instructions translated"
awk -v s="${share:-0}" -v f="${FLOOR:-99.9}" 'BEGIN {exit !(s >= f)}' || { echo "$GAME: under ${FLOOR:-99.9} %"; exit 1; }
