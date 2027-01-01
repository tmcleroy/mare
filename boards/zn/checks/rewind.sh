#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# Rewind: while it is held each moment gone back to is on the screen, the very picture that was shown when the game was there.
#   boards/zn/checks/rewind.sh BUILD_FOLDER GAME ROMS   (FEATURES=ID,...: more on)
set -eu
build=$1 game=$2 roms=$3
coin=$(sed -n 's/^check_coin = //p' "games/$game/game.cfg"); coin=${coin:-400} # (state.sh)
work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
MARE_CLOCK=1798000000 MARE_SHOWN_LOG=$work/shown; export MARE_CLOCK MARE_SHOWN_LOG
export SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy SDL_JOYSTICK_HIDAPI=0 SDL_JOYSTICK_MFI=0 SDL_JOYSTICK_IOKIT=0
"$build/$game" --roms "$roms" --software --mute --speed 0 --frames $((coin + 700)) --saves "$work" --settings "$work/s.ini" --features rewind,-run_ahead${FEATURES:+,$FEATURES} \
    --system "$((coin - 40)):5:0x4" --system "$coin:5:0x4" --system "$((coin + 40)):5:0x10" --press "$((coin + 100)):5:0x10" --press "$((coin + 200)):200:0x14" \
    --press "$((coin + 500)):80:0x20000" > "$work/log" 2>&1 || { cat "$work/log"; exit 1; }
awk -v game="$game" '
    # (a frame number that does not go up: gone back)
    NR > 1 && $1 <= last { back++; if (!($1 in was) || was[$1] != $2) { wrong++; if (wrong <= 3) at = at " " $1 } if ($2 != before) moved++ }
    NR == 1 || $1 > last { was[$1] = $2 }
    { last = $1; before = $2 }
    END {
        bad = wrong || moved < 5
        printf "%s rewind %s: %d looks back, %d of them another picture, %d not the one of that frame%s\n", bad ? "FAIL" : "ok", game, back, moved, wrong, wrong ? " (frame" at ")" : ""
        exit bad
    }' "$work/shown"
