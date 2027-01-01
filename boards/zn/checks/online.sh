#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# Online play between two copies of a game on this machine, hidden, over a made-up bad line: both players put coins in, start
# and press things of their own, so that guesses are wrong and frames are run again. The hash of the game at every second's
# confirmed frame must be the same on both sides.
#   boards/zn/checks/online.sh BUILD_FOLDER GAME ROMS [FRAMES]   (FRAMES: 2400 from the coins, unless said)
#   SHOTS=FOLDER: a picture from each side now and then, to see that two are playing
#   FAKE=LAG:JITTER:LOSS (40:8:1: ms each way, ms, in a hundred)   PORT=7911   SEED=1
#   KEEP=FILE: the host's hashes kept there
#   WATCH=1: a third copy comes to watch 15 seconds after the other two began, and another at 30: each one's game must be the match's
#   FEATURES=ID,ID: options on on both sides   FEATURES_A=ID,ID: on the host only   FEATURES_B=ID,ID: on the joining side only
#   JOIN_BUILD=FOLDER: the joining side's program, from another build: one of the same sources must be let in, whatever its version.txt says
#   CARD=1: each in a hidden window with the graphics card, not the software renderer (Internal resolution's larger picture is made there)
# (a board with a clock, System 12's: the two sides' clocks are years apart, and the host's must be the match's)
set -eu
build=$1 game=$2 roms=$3
here=$(cd "$(dirname "$0")/../../.." && pwd)
coins=$(sed -n 's/^check_coin = //p' "$here/games/$game/game.cfg"); coins=${coins:-900}
frames=${4:-$((coins + 2400))} fake=${FAKE:-40:8:1} port=${PORT:-7911} seed=${SEED:-1}
work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
renderer=--software
if [ -n "${CARD:-}" ]; then renderer=; export MARE_HIDDEN_WINDOW=1; else export SDL_VIDEODRIVER=dummy; fi
export SDL_JOYSTICK_HIDAPI=0 SDL_JOYSTICK_MFI=0 SDL_JOYSTICK_IOKIT=0
# One side's play: SEED COIN START (the bits of each)
play() {
    awk -v seed="$1" -v coin="$2" -v start="$3" -v from="$coins" -v until="$frames" 'BEGIN {
        srand(seed)
        for (f = from + seed % 7 * 5; f < until; f += 600) printf "--system %d:5:%s --system %d:5:%s --system %d:5:%s ", f, coin, f + 30, coin, f + 70, start
        split("0 1 2 4 8 5 6 9 10", ways, " ")
        for (f = from + 120; f < until; f += n) {
            n = 4 + int(rand() * 20)
            printf "--press %d:%d:%d ", f, n, ways[1 + int(rand() * 9)] + 16 * int(rand() * 8)
        }
    }'
}
side() {
    name=$1; shift
    mkdir -p "$work/$name"
    [ -z "${HOST_CARD:-}" ] || [ "$name" != host ] || cp "$HOST_CARD" "$work/$name/card.bin" # (a G-Net's card, written to on one side only)
    shots=; [ -z "${SHOTS:-}" ] || for f in 400 900 1500 2300; do shots="$shots --shot $((coins + f)):$SHOTS/$game-$name-$f.png"; done
    [ -z "${LISTS:-}" ] || export MARE_SHARP_LOG="$LISTS-$name" # (a line for each larger picture made: that there were any)
    from=$build; [ "$name" = host ] || from=${JOIN_BUILD:-$build}
    "$from/$game" --roms "$roms" $renderer --mute --real-time --net-service off --net-lan off --net-forward off --net-fake "$fake" --frames "$frames" --saves "$work/$name" \
        --settings "$work/$name/settings.ini" --net-hashes "$work/$name.txt" $shots "$@" > "$work/$name.log" 2>&1 || { cat "$work/$name.log"; return 1; }
}
both=${FEATURES:-}${FEATURES_A:+${FEATURES:+,}$FEATURES_A} second=${FEATURES:-}${FEATURES_B:+${FEATURES:+,}$FEATURES_B}
MARE_CLOCK=865166400 side host --host "$port" ${WATCH:+--net-spectators} ${both:+--features "$both"} $(play "$seed" 0x4 0x10) & a=$!
sleep 1
MARE_CLOCK=1798000000 side join --join "127.0.0.1:$port" ${second:+--features "$second"} $(play $((seed + 1000)) 0x8 0x20) & b=$!
if [ -n "${WATCH:-}" ]; then
    (sleep 15; side watch1 --watch "127.0.0.1:$port") & c=$!
    (sleep 30; side watch2 --watch "127.0.0.1:$port") & d=$!
fi
wait $a; wait $b
if [ -n "${WATCH:-}" ]; then
    wait $c || true; wait $d || true
    for n in 1 2; do
        seen=$(wc -l < "$work/watch$n.txt" | tr -d ' ')
        [ "$seen" -ge 10 ] || { echo "online $game: a viewer saw only $seen seconds"; tail -5 "$work/watch$n.log"; exit 1; }
        # (every second it saw, as the host had it)
        if grep -vxFf "$work/host.txt" "$work/watch$n.txt" > "$work/other"; then echo "online $game: a viewer's game is another"; head -3 "$work/other"; exit 1; fi
        grep -h "spectat" "$work/watch$n.log" | head -2; echo "online $game: a viewer saw $seen seconds of the match, the same"
    done
fi
lines=$(wc -l < "$work/host.txt" | tr -d ' ')
[ "$lines" -ge $((frames / 60 - 5)) ] || { echo "online $game: only $lines hashes"; tail -4 "$work/host.log"; exit 1; }
[ -z "${KEEP:-}" ] || cp "$work/host.txt" "$KEEP" # (the match's hashes, to compare with another run)
cmp "$work/host.txt" "$work/join.txt" && echo "online $game: the same at $lines seconds ($(grep '^online: frame' "$work/join.log" | tail -1 | sed 's/^online: frame [0-9]*, //'))"
grep -h "^early frame:" "$work/host.log" "$work/join.log" || true # (Early frame on a side: how often it had something to do)
