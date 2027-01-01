#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
#
# Two of the Online page's rows, which only the window program has, between two hidden windows on this machine:
#
# Short taps in network waits (always kept since 2026-12-29): the joining side is held still 70 ms, and every fourth time 300, which makes the host wait
# for it. In each wait the host's player presses a button at 5 ms and lets go at 20 (NAOMICOMP_TAP_IN_WAIT). The
# frame that ends a wait must have the button if the tap is under 100 ms old (port/online_taps.h) and not if it is older;
# and both sides' hashes are the same.
#
# Unlisted match: a host asking to be listed is in the lobby of the service's loopback copy (Node.js 22), and with the row
# on is not, while its code still lets the other side in.
#
# Gadgets (the Gadgets page): on in both players' settings.ini, shown beside the picture alone, and none in a match, which
# keeps them off (port/netplay.cpp's NetPage); both sides' hashes the same.
#
#   GAME=<id> ROMS=<folder of sets> tools/check_online_window.sh [FRAMES]
#
# The game's window program built (build/<id>/<id>). FRAMES: 1500 unless said.
set -u
GAME=${GAME:?which game: GAME=<id>}
ROMS=${ROMS:?the folder of sets: ROMS=<folder>}
FRAMES=${1:-1500}
cd "$(dirname "$0")/.."
program=build/$GAME/$GAME
[ -x "$program" ] || { echo "no $program: build it first"; exit 2; }
work=$(mktemp -d "${TMPDIR:-/tmp}/naomicomp-window.XXXXXX")
pids=()
trap 'for p in ${pids[@]+"${pids[@]}"}; do kill -CONT "$p" 2>/dev/null; kill "$p" 2>/dev/null; done; if [ "${KEEP:-}" = 1 ]; then echo "logs: $work"; else rm -rf "$work"; fi' EXIT
start() { # NAME, then arguments: `started` is its process
    local name=$1; shift
    NAOMICOMP_HIDDEN_WINDOW=1 "$program" --mute --settings "$work/$name.ini" --saves "$work/$name.saves" --game "games/$GAME/game.cfg" \
        --roms "$ROMS" --net-name "$name" "$@" 2> "$work/$name.err" &
    started=$!
    pids+=("$started")
}
said() { # FILE WORDS: up to 60 seconds for them
    for _ in $(seq 600); do grep -q "$2" "$1" 2>/dev/null && return 0; sleep 0.1; done
    echo "FAILED: $(basename "$1") never said '$2'"; tail -3 "$1"; exit 1
}
failed=0
for choice in 0; do # (the taps are always kept now; "Current state", 1, was a choice until 2026-12-29)
    port=$((36000 + RANDOM % 1000))
    export NAOMICOMP_TAP_IN_WAIT=200
    start "host$choice" --frames "$FRAMES" --hash-log "$work/host$choice.txt" --host "$port" --net-service off
    host=$started
    unset NAOMICOMP_TAP_IN_WAIT
    sleep 1
    start "join$choice" --frames "$FRAMES" --hash-log "$work/join$choice.txt" --features fps_counter=0 --join "127.0.0.1:$port" --net-service off
    join=$started
    said "$work/host$choice.err" "the match is on"
    turn=0
    while kill -0 "$host" 2>/dev/null && kill -0 "$join" 2>/dev/null; do
        sleep 0.4
        turn=$((turn + 1))
        kill -STOP "$join" 2>/dev/null; sleep $([ $((turn % 4)) = 0 ] && echo 0.3 || echo 0.07); kill -CONT "$join" 2>/dev/null
    done
    wait "$host" "$join" 2>/dev/null
    # (the waits with a whole tap in them, by length: 5 ms before the tap; those within 10 ms of the limit left out)
    read -r short shortKept long longKept <<< "$(awk '
        /whole tap/ {tap = $NF}
        /the wait at/ && $6 == tap {ms = $8; at = tap; tap = ""; if (ms < 95) short++; else if (ms > 115) long++}
        /has it/ && $3 == at {if (ms < 95) shortKept++; else if (ms > 115) longKept++; at = ""}
        END {print short + 0, shortKept + 0, long + 0, longKept + 0}' "$work/host$choice.err")"
    a=$work/host$choice.txt b=$work/join$choice.txt
    shared=$(( $(wc -l < "$a") < $(wc -l < "$b") ? $(wc -l < "$a") : $(wc -l < "$b") ))
    [ "$choice" = 0 ] && name="Retain short taps" || name="Current state"
    wanted=$([ "$choice" = 0 ] && echo "$short" || echo 0)
    result="$name: of the taps inside a wait, $shortKept of $short reached the game (over 100 ms: $longKept of $long)"
    if [ "$short" -lt 5 ] || [ "$long" -lt 2 ] || [ "$shortKept" != "$wanted" ] || [ "$longKept" != 0 ]; then
        echo "FAILED: $result"; failed=1
    elif [ "$shared" -lt $((FRAMES * 8 / 10)) ] || ! cmp -s <(head -"$shared" "$a") <(head -"$shared" "$b"); then
        echo "FAILED: $name: the two sides' hashes differ, or are too few ($shared)"; failed=1
    else
        echo "ok: $result; $shared frames the same on both sides"
    fi
done
servicePort=$((35000 + RANDOM % 1000))
PORT=$servicePort node online/dev-service.mjs > "$work/service.log" 2>&1 &
pids+=("$!")
sleep 1.5
export NAOMICOMP_NET_SERVICE="http://127.0.0.1:$servicePort"
for unlisted in 0 1; do
    start "lobby$unlisted" --frames 200 --net-list --features "online_unlisted=$unlisted" --host $((36000 + RANDOM % 1000))
    host=$started
    said "$work/lobby$unlisted.err" "the match's code is"
    code=$(grep -o "the match's code is [A-Z0-9-]*" "$work/lobby$unlisted.err" | awk '{print $5}')
    sleep 1
    protocol=$(sed -n 's/.* kLobbyProtocol = \([0-9]*\);.*/\1/p' port/netplay.h) # (the lobby the front end's games share)
    seen=$(curl -s "$NAOMICOMP_NET_SERVICE/v1/lobby?protocol=$protocol" | grep -c "\"name\":\"lobby$unlisted\"")
    start "guest$unlisted" --frames 200 --features fps_counter=0 --join "$code"
    guest=$started
    said "$work/lobby$unlisted.err" "the match is on"
    wait "$host" "$guest" 2>/dev/null
    if [ "$seen" = $((1 - unlisted)) ]; then
        echo "ok: Unlisted match $([ "$unlisted" = 1 ] && echo "on: not in the lobby" || echo "off: in the lobby"), and joined by its code"
    else
        echo "FAILED: with Unlisted match $unlisted the lobby shows $seen of it"; failed=1
    fi
done
# (the window's right margin, beside the 4:3 picture, at most this bright: none of the gadgets' panels there)
margin() { magick "$1" -gravity NorthEast -crop 160x360+0+0 +repage -format "%[fx:maxima]" info: 2>/dev/null || echo 1; }
gadgetsIni() { printf '[features]\npreset = custom\ngadget_speed = 1\ngadget_fps = 1\ngadget_controls = 1\n' > "$work/$1.ini"; }
gadgetsIni alone
start alone --frames 300 --window-size 1280x720 --window-shot 299:"$work/alone.png"
wait "$started" 2>/dev/null
port=$((36000 + RANDOM % 1000))
gadgetsIni ghost
gadgetsIni gjoin
start ghost --frames "$FRAMES" --window-size 1280x720 --hash-log "$work/ghost.txt" --window-shot $((FRAMES * 3 / 4)):"$work/ghost.png" --host "$port" --net-service off
host=$started
sleep 1
start gjoin --frames "$FRAMES" --window-size 1280x720 --hash-log "$work/gjoin.txt" --window-shot $((FRAMES * 3 / 4)):"$work/gjoin.png" --join "127.0.0.1:$port" --net-service off
join=$started
said "$work/ghost.err" "the match is on"
wait "$host" "$join" 2>/dev/null
a=$work/ghost.txt b=$work/gjoin.txt
shared=$(( $(wc -l < "$a") < $(wc -l < "$b") ? $(wc -l < "$a") : $(wc -l < "$b") ))
alone=$(margin "$work/alone.png") hosting=$(margin "$work/ghost.png") joining=$(margin "$work/gjoin.png")
if ! awk -v a="$alone" -v h="$hosting" -v j="$joining" 'BEGIN {exit !(a > 0.2 && h < 0.05 && j < 0.05)}'; then
    echo "FAILED: Gadgets: the margin's brightest alone $alone, in the match $hosting and $joining"; failed=1
elif [ "$shared" -lt $((FRAMES * 8 / 10)) ] || ! cmp -s <(head -"$shared" "$a") <(head -"$shared" "$b"); then
    echo "FAILED: Gadgets: the two sides' hashes differ, or are too few ($shared)"; failed=1
else
    echo "ok: Gadgets: on in both settings, shown alone, none in the match on either side; $shared frames the same on both sides"
fi
exit $failed
