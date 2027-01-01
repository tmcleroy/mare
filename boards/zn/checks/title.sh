#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# Straight to the title (game.cfg's title_frame, title_frame_new): from a blank EEPROM and then from the one that left, with free play and
# without, the game is frame for frame where the whole boot shown leaves it, from the title on; the boot is run much faster than it plays;
# and a first start leaves an EEPROM kept. No window.
#   boards/zn/checks/title.sh BUILD_FOLDER GAME ROMS
set -eu
build=$1 game=$2 roms=$3
of() { sed -n "s/^$1 = //p" "games/$game/game.cfg"; }
kept=$(of title_frame); [ -n "$kept" ] || { echo "title $game: no title_frame"; exit 1; }
new=$(of title_frame_new); new=${new:-$kept} whole=$(of eeprom_frame); whole=${whole:-$new}
work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
MARE_CLOCK=1798000000 SDL_VIDEODRIVER=dummy SDL_JOYSTICK_HIDAPI=0 SDL_JOYSTICK_MFI=0 SDL_JOYSTICK_IOKIT=0
export MARE_CLOCK SDL_VIDEODRIVER SDL_JOYSTICK_HIDAPI SDL_JOYSTICK_MFI SDL_JOYSTICK_IOKIT
# NAME FRAMES FEATURES [MORE]: a coin and Start a second after the title
play() {
    name=$1 until=$2 options=$3; shift 3
    mkdir -p "$work/$name"
    "$build/$game" --roms "$roms" --software --mute --frames "$until" --saves "$work/$name" --settings "$work/$name.ini" --features "$options" --state-log "$work/$name.txt" "$@" > "$work/$name.log" 2>&1 ||
        { echo "title $game: $name stopped: $(tail -1 "$work/$name.log")"; exit 1; }
}
same() { # A B FROM
    tail -n "+$(($3 + 1))" "$work/$1.txt" > "$work/a"; tail -n "+$(($3 + 1))" "$work/$2.txt" > "$work/b"
    [ -s "$work/a" ] && cmp -s "$work/a" "$work/b" || { echo "title $game: $1 and $2 DIFFER from frame $3 on"; exit 1; }
}
for free in 0 1; do
    rm -rf "$work/straight" "$work/whole"
    for from in "$new" "$kept"; do # (the first start, then one with what that left)
        end=$((from + 400)); [ "$from" != "$new" ] || [ "$whole" -le "$end" ] || end=$((whole + 50))
        press="--system $((from + 60)):6:0x4 --system $((from + 100)):6:0x4 --system $((from + 150)):6:0x10"
        began=$(date +%s); play straight "$end" "boot=0,free_play=$free" --real-time $press; middle=$(date +%s)
        play whole "$end" "boot=1,free_play=$free" $press
        same straight whole "$from"
        # (played as fast as it is meant to be: what is not shown must take less than half its time)
        took=$((middle - began)) shown=$(((end - from) / 60)) boot=$((from / 60))
        [ $((took - shown)) -le $((boot / 2 + 2)) ] || slow="; the $boot seconds of the boot took $((took - shown))"
        # (a game that never writes to its EEPROM leaves none)
        [ -e "$work/straight/eeprom.bin" ] || none="; it leaves no EEPROM"
        cmp -s "$work/straight/eeprom.bin" "$work/whole/eeprom.bin" || [ -n "${none:-}" ] || { echo "title $game: the EEPROMs kept differ"; exit 1; }
    done
done
echo "title $game: ok at frame $kept${new:+, first start $new}${none:-}${slow:-}"
