#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# A game whose settings change all the time while it is played (MARE_CHANGES): in a hidden window with the graphics card, once with the larger
# picture followed on a thread of its own and once drawn all at once (MARE_SHARP_INLINE). It must reach the end both times, with the same
# state at every frame; then it is closed at other moments, which must end it without a crash or a wait.
#   boards/zn/checks/changes.sh BUILD_FOLDER GAME ROMS [FRAMES] [SEED...]
set -eu
build=$1 game=$2 roms=$3 frames=${4:-6000}; shift 3; [ $# = 0 ] || shift
work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
export MARE_CLOCK=1798000000 MARE_HIDDEN_WINDOW=1 MARE_NO_AHEAD_EARLY=1 SDL_AUDIODRIVER=dummy SDL_JOYSTICK_HIDAPI=0 SDL_JOYSTICK_MFI=0 SDL_JOYSTICK_IOKIT=0
coin=$(sed -n 's/^check_coin = //p' "games/$game/game.cfg"); coin=${coin:-900}
play=$(awk -v from="$coin" -v until="$((coin + frames))" 'BEGIN { srand(5)
    for (f = from; f < until; f += 420) printf "--system %d:5:4 --system %d:5:16 ", f, f + 60
    for (f = from + 120; f < until; f += n) { n = 4 + int(rand() * 20); printf "--press %d:%d:%d ", f, n, 1 + int(rand() * 127) } }')
run() { # NAME FRAMES SEED
    home=$(mktemp -d "$work/$1.XXXXXX") # (a new one each time: nothing saved by the run before)
    MARE_HOME="$home" MARE_CHANGES=$3 "$build/$game" --roms "$roms" --mute --saves "$home" --settings "$home/settings.ini" --features free_play=1,internal_resolution=4x \
        --frames "$2" --state-log "$work/$1.txt" $play > "$work/$1.log" 2>&1 || { echo "changes $game: stopped with $? (seed $3, $2 frames)"; tail -5 "$work/$1.log"; exit 1; }
}
for seed in "${@:-1}"; do
    run follow "$((coin + frames))" "$seed"
    (export MARE_SHARP_INLINE=1; run inline "$((coin + frames))" "$seed")
    # (Ehrgeiz: a state saved by a script can land a frame earlier or later from run to run, in either way, docs/ZN.md; so when the two
    # differ, the way without the thread again, up to six times: one of its runs must be the thread's, whole. Said when it was needed)
    again=0
    while ! cmp -s "$work/follow.txt" "$work/inline.txt"; do
        again=$((again + 1))
        [ "$again" -le 6 ] || { cmp "$work/follow.txt" "$work/inline.txt"; exit 1; }
        (export MARE_SHARP_INLINE=1; run inline "$((coin + frames))" "$seed")
    done
    [ "$again" = 0 ] || echo "changes $game: seed $seed: the same as the way without the thread at its run $((again + 1))"
    echo "changes $game: seed $seed: $(grep -c "^changes:" "$work/follow.log") changes ($(grep "^changes:" "$work/follow.log" | awk '{print $4}' | sort | uniq -c | awk '{printf "%s%s %s", (NR > 1 ? ", " : ""), $1, $2}')); the same state at $(wc -l < "$work/follow.txt" | tr -d ' ') frames; shaders: $(grep -ci "didn't load\|drawn without" "$work/follow.log" || true) not loaded"
done
n=0; while [ $n -lt 12 ]; do n=$((n + 1)); run end "$((coin + 150 + n * 37))" "$n"; done
echo "changes $game: closed in the middle $n times, each time clean"
