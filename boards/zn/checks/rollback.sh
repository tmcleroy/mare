#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# Online play's rollback, with no network and no window: every frame is run first with other controls and put back, and the
# game must be at the same state at every frame as when it is just played.
#   boards/zn/checks/rollback.sh BUILD_FOLDER GAME ROMS [FRAMES]
#   FEATURES=ID,ID: options on in both runs   FEATURES_B=ID,ID: in the second only, for what must not touch the game (hit_boxes)
#   COIN=no: no coin put in, for free play to do
set -eu
build=$1 game=$2 roms=$3
coin=$(sed -n 's/^check_coin = //p' "games/$game/game.cfg"); coin=${coin:-400} # (state.sh)
frames=${4:-$((coin + 500))}
coins="--system $((coin - 40)):5:0x4 --system $coin:5:0x4"; [ "${COIN:-}" = no ] && coins=
work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
MARE_CLOCK=1798000000; export MARE_CLOCK # (the board's clock: both runs start at the same second)
export SDL_VIDEODRIVER=dummy SDL_JOYSTICK_HIDAPI=0 SDL_JOYSTICK_MFI=0 SDL_JOYSTICK_IOKIT=0 # (a gamepad in use on this Mac is not the check's)
run() {
    name=$1; shift
    mkdir -p "$work/$name"
    "$build/$game" --roms "$roms" --software --mute --frames "$frames" --saves "$work/$name" $coins --system "$((coin + 40)):5:0x10" \
        --press "$((coin + 100)):5:0x10" --press "$((coin + 200)):300:0x14" --state-log "$work/$name.txt" "$@" > "$work/$name.log" 2>&1 || { cat "$work/$name.log"; return 1; }
}
both=${FEATURES:-} second=${FEATURES:-}${FEATURES_B:+${FEATURES:+,}$FEATURES_B}
run plain ${both:+--features "$both"} & a=$!
run back --rollback-test ${second:+--features "$second"} & b=$!
wait $a; wait $b
[ -s "$work/plain.txt" ] || { echo "rollback: no states logged"; exit 1; }
cmp "$work/plain.txt" "$work/back.txt" && echo "rollback $game: the same at $(wc -l < "$work/plain.txt" | tr -d ' ') states"
