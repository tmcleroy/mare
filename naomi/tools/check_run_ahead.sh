#!/bin/zsh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
#
# Run-ahead (port/main.cpp) changes the picture alone: the game's own frames must be the same with it, whatever else is on.
#
#   AIDS=...     the same play with it off and at AHEAD frames, with these features on (a training session's aids, say): every
#                frame's controls and hash the same
#   ONLINE=1     two copies play each other on this machine (packets late and lost, as tools/check_online.sh), the host with
#                it at AHEAD frames and the joining side without: every frame's hash the same on both. Online it hides no more
#                than the game's own lag (one frame where the game doesn't say), so frames shown any number ahead count there
#
# The frames asked for are run whether or not this machine keeps full speed with them, and it fails
# where fewer than half of the frames were shown ahead: then nothing was checked.
#
#   GAME=<id> tools/check_run_ahead.sh ROMS [FRAMES]   (after `make GAME=<id>`; two hidden windows at once; AHEAD=1..3, 3
#                 unless said; PRESS="--press F:N:MASK ... or --state-in FILE" to get it into play; KEEP=1 keeps the logs)
GAME=${GAME:?GAME=<id>}
ROMS=${1:?usage: GAME=<id> tools/check_run_ahead.sh ROMS [FRAMES]}
FRAMES=${2:-1500}
AHEAD=${AHEAD:-3}
OUT=$(mktemp -d)
trap '[ -n "$KEEP" ] && echo "logs: $OUT" || rm -rf $OUT' EXIT
export NAOMICOMP_HIDDEN_WINDOW=1 NAOMICOMP_AHEAD_LOG=1
port=$((37000 + RANDOM % 1000))
for n in 0 1; do
    side=()
    if [ -n "$ONLINE" ]; then
        [ $n = 0 ] && side=(--join 127.0.0.1:$port) || side=(--host $port)
        side+=(--net-service off --net-fake 50:25:5 --net-name side$n)
    fi
    build/$GAME/$GAME --game games/$GAME/game.cfg --roms $ROMS --mute --settings $OUT/$n.ini --saves $OUT/saves$n \
        --features free_play,${AIDS:+$AIDS,}run_ahead=$((n * (AHEAD + 1))) ${=PRESS} $side --hash-log $OUT/hash$n --frames $FRAMES > $OUT/log$n 2>&1 &
done
wait
shown=$AHEAD
[ -n "$ONLINE" ] && shown="[1-$AHEAD]"
ran=$(grep "frames shown 1 ahead" $OUT/log1 | grep -o "$shown ahead [0-9]*" | awk '{n += $3} END {print n + 0}')
[ -n "$ONLINE" ] && shown="1 to $AHEAD"
shared=$(($(wc -l < $OUT/hash0) < $(wc -l < $OUT/hash1) ? $(wc -l < $OUT/hash0) : $(wc -l < $OUT/hash1)))
what="$GAME: run-ahead $AHEAD${ONLINE:+, online}${AIDS:+, with aids}"
if [ "${ran:-0}" -lt $((FRAMES / 2)) ] || [ $shared -lt $((FRAMES * 9 / 10)) ]; then
    echo "FAILED: $what: only ${ran:-0} frames were shown $shown ahead, $shared logged"; tail -n 3 $OUT/log0 $OUT/log1; exit 1
fi
if ! cmp -s <(head -$shared $OUT/hash0) <(head -$shared $OUT/hash1); then
    echo "FAILED: $what: the frames differ from $(diff <(head -$shared $OUT/hash0) <(head -$shared $OUT/hash1) | sed -n 2p)"; exit 1
fi
echo "ok: $what: $shared frames the same, $ran shown $shown ahead$(grep -o '; [0-9]* rollbacks, [0-9]* frames run again' $OUT/log1 | tail -1)"
