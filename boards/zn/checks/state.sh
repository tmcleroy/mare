#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# Save states: a board saved and made anew from what was saved every 37 frames is the same at every frame (RAM, video memory,
# sound, clock) as one left alone, through the start-up, a credit and the play after it.
#   boards/zn/checks/state.sh BUILD_FOLDER GAME ROMS [FRAMES]   (then, where BUILD_FOLDER/GAME is built, the same through a slot's file)
#   SLOWDOWN_OFF=1: with Slowdown: Off; SLOWDOWN_OFF=N: Off and back every N frames (docs/SLOWDOWN.md)
set -eu
build=$1 game=$2 roms=$3
# (two coins, which some games want; when the game takes one: game.cfg's check_coin; the frames run on from there into play)
coin=$(sed -n 's/^check_coin = //p' "games/$game/game.cfg"); coin=${coin:-900}
frames=${4:-$((coin + 600))}
MARE_CLOCK=1798000000; export MARE_CLOCK # (the board's clock: every run starts at the same second)
# (the game with its code translated, where that is built: make check-native)
program=$build/checks/$game-headless; [ -x "$program" ] || program=$build/mare-zn-headless
work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
# (each board's own headless program, and its names for the cabinet's ports)
if grep -q '^board = stv' "games/$game/game.cfg"; then
    headless=mare-stv-headless cabinet=c player=a coin_bit=0x01 start_bit=0x10 first=0x01 other=0x02
elif grep -q '^board = model2' "games/$game/game.cfg"; then
    headless=mare-model2-headless cabinet=s player=1 coin_bit=0x01 start_bit=0x10 first=0x01 other=0x02
elif grep -q '^board = kaneko' "games/$game/game.cfg"; then
    headless=mare-kaneko-headless cabinet=s player=1 coin_bit=0x04 start_bit=0x01 first=0x10 other=0x08
else
    headless=mare-zn-headless cabinet=system player=p1 coin_bit=0x10 start_bit=0x01 first=0x10 other=0x04
fi
headless=$build/$headless
[ ! -x "$build/checks/$game-headless" ] || headless=$build/checks/$game-headless # (the game's code translated, where it is)
run() {
    name=$1; shift
    "$headless" --game "games/$game/game.cfg" --roms "$roms" --frames "$frames" --hold "$cabinet:$((coin - 40)):$((coin - 35)):$coin_bit" --hold "$cabinet:$coin:$((coin + 5)):$coin_bit" \
        --hold "$cabinet:$((coin + 40)):$((coin + 45)):$start_bit" --hold "$player:$((coin + 100)):$((coin + 105)):$first" \
        --hold "$player:$((coin + 200)):99999:$first" --hold "$player:$((coin + 400)):$((coin + 430)):$other" \
        --hash-log "$work/$name.txt" $off "$@" > "$work/$name.log" 2>&1 || { cat "$work/$name.log"; return 1; }
}
off=; case ${SLOWDOWN_OFF:-} in '') ;; 1) off="--slowdown-off yes" ;; *) off="--slowdown-every $SLOWDOWN_OFF" ;; esac
run plain & a=$!
run anew --restore-every 37 & b=$!
wait $a; wait $b
[ -s "$work/plain.txt" ] || { echo "state: nothing logged"; exit 1; }
cmp "$work/plain.txt" "$work/anew.txt" && echo "state $game: the same at $(wc -l < "$work/plain.txt" | tr -d ' ') frames ($(sed -En 's/^(clocks|first CPU|i960): ([0-9.]*) % translated.*/\2/p' "$work/anew.log") % translated)"

# And as a player does it, with the game's own program: a state saved to the slot's file in play, the program quit, and the
# file loaded in a fresh one; from there each frame's state (the front end's --state-log) is as the first run's
program=$build/$game
[ -x "$program" ] || exit 0
title=$(sed -n 's/^title_frame = //p' "games/$game/game.cfg"); title=${title:-600}
save=$((title + 900)) last=$((title + 1500))
fe() {
    name=$1; shift
    mkdir -p "$work/$name"
    SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy SDL_JOYSTICK_HIDAPI=0 SDL_JOYSTICK_MFI=0 SDL_JOYSTICK_IOKIT=0 \
        "$program" --roms "$roms" --software --mute --features "free_play=1${SLOWDOWN_OFF:+,slowdown_off=1}" --settings "$work/$name.ini" --state-log "$work/$name.states" "$@" \
        > "$work/$name.felog" 2>&1 || { echo "state $game: the $name run stopped:"; tail -5 "$work/$name.felog"; return 1; }
}
presses=""
for at in 0 60 120 240; do presses="$presses --system $((title + 300 + at)):6:0x10"; done
for at in $(seq $((title + 500)) 24 $((save - 30))); do presses="$presses --press $at:6:0x10"; done
# shellcheck disable=SC2086
fe first --saves "$work/first" --frames "$last" --save-slot "$save" $presses
fe fresh --saves "$work/first" --frames "$((last - save + 60))" --load-slot 1
from=$(sed -En 's/^.*state: slot [0-9]+ loaded, the board at frame ([0-9]+).*/\1/p' "$work/fresh.felog")
[ -n "$from" ] || { echo "state $game: the slot did not load in a fresh program"; tail -5 "$work/fresh.felog"; exit 1; }
end=$(awk 'END { print $1 }' "$work/first.states")
awk -v from="$from" -v end="$end" '$1 > from && $1 <= end' "$work/first.states" > "$work/first.after"
awk -v from="$from" -v end="$end" '$1 > from && $1 <= end' "$work/fresh.states" > "$work/fresh.after"
[ -s "$work/first.after" ] || { echo "state $game: nothing after the save to compare"; exit 1; }
cmp "$work/first.after" "$work/fresh.after" && echo "state $game: saved to its file and loaded in a fresh program, the same at $(wc -l < "$work/first.after" | tr -d ' ') frames after"
