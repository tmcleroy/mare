#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# When a picture is shown (docs/MODEL2.md, From the finished list to the screen) is no part of the game: the states are the same at every
# frame with Draw at once and without, its pictures are others, and with every frame run first with other controls and put back (online
# play's rollback) every picture shown is the same, so the lists that wait went back too. Then: that making the board's picture, which runs
# on into the next blank, leaves nothing changed in the whole board, at every frame of a play.
#   boards/model2/checks/shown.sh BUILD_FOLDER GAME ROMS [FRAMES]
set -eu
build=$1 game=$2 roms=$3
coin=$(sed -n 's/^check_coin = //p' "games/$game/game.cfg"); coin=${coin:-900}
frames=${4:-$((coin + 1500))}
work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
export SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy SDL_JOYSTICK_HIDAPI=0 SDL_JOYSTICK_MFI=0 SDL_JOYSTICK_IOKIT=0
run() {
    name=$1; shift
    mkdir -p "$work/$name"
    MARE_SHOWN_LOG="$work/$name.shown" "$build/$game" --roms "$roms" --software --mute --speed 0 --frames "$frames" --saves "$work/$name" --settings "$work/$name/s.ini" \
        --system "$((coin - 40)):5:0x4" --system "$coin:5:0x4" --system "$((coin + 40)):5:0x10" --press "$((coin + 100)):5:0x10" --press "$((coin + 700)):300:0x14" \
        --press "$((coin + 1100)):200:0x28" --state-log "$work/$name.txt" "$@" > "$work/$name.log" 2>&1 || { cat "$work/$name.log"; return 1; }
}
run plain --features -draw_at_once & a=$!
run once --features draw_at_once & b=$!
run back --features -draw_at_once --rollback-test & c=$!
"$build/checks/$game-headless" --game "games/$game/game.cfg" --roms "$roms" --frames "$frames" --play 98:900 --no-picture --look-check > "$work/look.log" 2>&1 & d=$!
wait $a; wait $b; wait $c
wait $d || { tail -1 "$work/look.log"; exit 1; }
[ "$(wc -l < "$work/plain.txt")" -ge $((frames - 5)) ] && [ -s "$work/plain.shown" ] || { echo "shown $game: too little logged"; exit 1; }
cmp "$work/plain.txt" "$work/once.txt" || { echo "shown $game: Draw at once changes the game"; exit 1; }
cmp "$work/plain.txt" "$work/back.txt" || { echo "shown $game: rollback changes the game"; exit 1; }
# (the pictures by their frame: a frame may be asked for more than once)
sort -u "$work/plain.shown" > "$work/a"; sort -u "$work/back.shown" > "$work/b"; sort -u "$work/once.shown" > "$work/c"
cmp "$work/a" "$work/b" || { echo "shown $game: rollback changes a picture"; exit 1; }
other=$(comm -13 "$work/a" "$work/c" | wc -l | tr -d ' ')
[ "$other" -gt $((frames / 4)) ] || { echo "shown $game: Draw at once shows the same pictures ($other others)"; exit 1; }
echo "shown $game: the same states at $frames frames with Draw at once ($other pictures sooner) and in rollback, which shows the same $(wc -l < "$work/a" | tr -d ' ') pictures; no trace of the look ahead"
