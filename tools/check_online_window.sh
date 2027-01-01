#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE; from naomi/tools/check_online_window.sh.
#
# Two of the Online page's rows in the ZN, ST-V and Model 2 games, between two hidden windows on this machine:
#
# Short taps in network waits (always kept since 2026-12-29): the joining side is held still 70 ms, and every fourth time 300, which makes the host wait
# for it. In each wait the host's player presses button 1 at 5 ms and lets go at 20 (MARE_TAP_IN_WAIT). The frame that ends a wait must have the button if the tap is under 100 ms old (naomi/port/online_taps.h)
# and not if it is older; and both sides' hashes are the same.
#
# Unlisted match: a host asking to be listed is in the lobby of the service's loopback copy (online/dev-service.mjs,
# Node.js 22), and with the row on is not, while its code still lets the other side in.
#
#   GAME=<program> ROM=<its set> tools/check_online_window.sh [FRAMES]
#   (GAME=sfexp ROM=../zn-roms/sfexp.zip: the program build/sfexp, built.) FRAMES: 1500 unless said.
set -u
GAME=${GAME:?which program: GAME=<id>}
ROM=${ROM:?the set: ROM=<file>}
FRAMES=${1:-1500}
cd "$(dirname "$0")/.."
program=build/$GAME
[ -x "$program" ] || { echo "no $program: build it first"; exit 2; }
work=$(mktemp -d "${TMPDIR:-/tmp}/mare-window.XXXXXX")
pids=()
trap 'for p in ${pids[@]+"${pids[@]}"}; do kill -CONT "$p" 2>/dev/null; kill "$p" 2>/dev/null; done; if [ "${KEEP:-}" = 1 ]; then echo "logs: $work"; else rm -rf "$work"; fi' EXIT
start() { # NAME, then arguments: `started` is its process
    local name=$1; shift
    MARE_HIDDEN_WINDOW=1 "$program" --mute --settings "$work/$name.ini" --saves "$work/$name.saves" --roms "$ROM" \
        --net-name "$name" "$@" 2> "$work/$name.err" &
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
    export MARE_TAP_IN_WAIT=10
    start "host$choice" --frames "$FRAMES" --net-hashes "$work/host$choice.txt" --host "$port" --net-service off
    host=$started
    unset MARE_TAP_IN_WAIT
    sleep 1
    start "join$choice" --frames "$FRAMES" --net-hashes "$work/join$choice.txt" --join "127.0.0.1:$port" --net-service off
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
    elif [ "$shared" -lt 3 ] || ! cmp -s <(head -"$shared" "$a") <(head -"$shared" "$b"); then
        echo "FAILED: $name: the two sides' hashes differ, or are too few ($shared)"; failed=1
    else
        echo "ok: $result; $shared hashes the same on both sides"
    fi
done
servicePort=$((35000 + RANDOM % 1000))
PORT=$servicePort node online/dev-service.mjs > "$work/service.log" 2>&1 &
pids+=("$!")
sleep 1.5
export MARE_NET_SERVICE="http://127.0.0.1:$servicePort"
protocol=$((6000 + $(sed -n 's/.* kProtocol = \([0-9]*\);.*/\1/p' frontend/netplay.h))) # (kLobbyProtocol)
for unlisted in 0 1; do
    start "lobby$unlisted" --frames 300 --net-list --features "online_unlisted=$unlisted" --host $((36000 + RANDOM % 1000))
    host=$started
    said "$work/lobby$unlisted.err" "the match's code is"
    code=$(grep -o "the match's code is [A-Z0-9-]*" "$work/lobby$unlisted.err" | awk '{print $5}')
    sleep 1
    seen=$(curl -s "$MARE_NET_SERVICE/v1/lobby?protocol=$protocol" | grep -c "\"name\":\"lobby$unlisted\"")
    start "guest$unlisted" --frames 300 --join "$code"
    guest=$started
    said "$work/lobby$unlisted.err" "the match is on"
    wait "$host" "$guest" 2>/dev/null
    if [ "$seen" = $((1 - unlisted)) ]; then
        echo "ok: Unlisted match $([ "$unlisted" = 1 ] && echo "on: not in the lobby" || echo "off: in the lobby"), and joined by its code"
    else
        echo "FAILED: with Unlisted match $unlisted the lobby shows $seen of it"; failed=1
    fi
done
exit $failed
