#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# A set online (frontend/first_to.h): the host asks for first to 3 and fights, the other side only comes back in, over a made-up bad
# line, with a viewer who comes in the middle. Every game must be counted alike on the three machines, the set won, a rematch asked by
# both, and the next set begun from 0-0. It takes about twelve minutes, as the games are played at their own speed.
#   boards/zn/checks/online_set.sh BUILD_FOLDER GAME ROMS [FRAMES]    PORT=7911   WATCH_AFTER=150 (seconds)
#   KEEP=FOLDER: the logs, and a picture of the host's window every 1500 frames
set -eu
build=$1 game=$2 roms=$3 frames=${4:-40000}
here=$(cd "$(dirname "$0")/../../.." && pwd)
coins=$(sed -n 's/^check_coin = //p' "$here/games/$game/game.cfg"); coins=${coins:-900}
port=${PORT:-7911}
work=${KEEP:-$(mktemp -d)}; mkdir -p "$work"; [ -n "${KEEP:-}" ] || trap 'rm -rf "$work"' EXIT
export SDL_VIDEODRIVER=dummy SDL_JOYSTICK_HIDAPI=0 SDL_JOYSTICK_MFI=0 SDL_JOYSTICK_IOKIT=0
# HOLDS EVERY BITS: those bits from the coins to the end; and Start every four seconds
play() {
    awk -v every="$1" -v from="$coins" -v until="$frames" -v fights="$2" 'BEGIN {
        for (f = from; f < until; f += 240) printf "--system %d:5:0x10 ", f
        split("16 32 64 128 -1 16 0", moves, " ") # (buttons, going at the other, who may be on either side by now)
        for (f = from + 120; f < until; f += every) printf "--press %d:%d:%d ", f, fights ? 12 : 4, fights ? (moves[1 + int(f / every) % 7] < 0 ? 0 : moves[1 + int(f / every) % 7] + (int(f / 400) % 2 ? 4 : 8)) : 16
    }'
}
side() {
    name=$1; shift
    mkdir -p "$work/$name"
    "$build/$game" --roms "$roms" --software --mute --real-time --net-service off --net-lan off --net-forward off --net-fake 30:6:1 --saves "$work/$name" \
        --settings "$work/$name/settings.ini" --net-hashes "$work/$name.txt" "$@" > "$work/$name.log" 2>&1
}
shots=; [ -z "${KEEP:-}" ] || for f in $(seq 1500 1500 "$frames"); do shots="$shots --window-shot $f:$work/host-$f.bmp"; done
side host --host "$port" --net-spectators --net-name Ann --net-rematch --features online_first_to=1,free_play --frames "$frames" $shots $(play 18 1) & a=$!
sleep 1
side join --join "127.0.0.1:$port" --net-name Bo --net-rematch --frames "$frames" $(play 150 0) & b=$!
(sleep "${WATCH_AFTER:-150}"; side watch --watch "127.0.0.1:$port" --frames "$frames") & c=$!
wait $a; wait $b; wait $c || true
for name in host join watch; do grep -E "won a game|rematch:" "$work/$name.log" | sed 's/^online: //' > "$work/$name.set" || true; done
cat "$work/host.set"
fail() { echo "online set $game: $1"; exit 1; }
cmp "$work/host.txt" "$work/join.txt" || fail "the games came apart"
cmp "$work/host.set" "$work/join.set" || fail "the two sides counted otherwise"
grep -q "the set won" "$work/host.set" || fail "no set was won"
grep -q "rematch" "$work/host.set" || fail "no rematch"
seen=$(wc -l < "$work/watch.set" | tr -d ' ')
[ "$seen" -gt 0 ] && tail -n "$seen" "$work/host.set" | cmp - "$work/watch.set" || fail "the viewer counted otherwise"
echo "online set $game: ok, a viewer who came at $(sed -n 's/^online: set: //p' "$work/watch.log")"
