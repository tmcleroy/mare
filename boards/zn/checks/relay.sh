#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE, after naomicomp's and cps2recomp's.
# Online play through the relay (frontend/turn_client.h, frontend/netplay.h's RelaySocket) on this machine: a TURN server (coturn, on
# this machine's LAN address), the online service's loopback copy (online/dev-service.mjs) and two copies of the game joining by a
# code. Each side is `on` (the relay beside the direct addresses, the last resort) or `only` (--net-relay only: nothing directly).
# Each case must make the match and play it alike with packets late and lost; both sides must know when it goes through the
# relay; on:on must be off it soon, and late:on (the host lets nothing in directly for 14 seconds)
# must move off it in the middle of the match (its first seconds: online.sh plays the game). Each side is given a server that never answers first, and must go on to the real one.
#   boards/zn/checks/relay.sh BUILD_FOLDER GAME ROMS [FRAMES]   CASES="on:only only:on only:only on:on late:on"
set -u
build=$1 game=$2 roms=$3 frames=${4:-900}
cases=${CASES:-"on:only only:on only:only on:on late:on"}
here=$(cd "$(dirname "$0")/../../.." && pwd)
turnserver=$(command -v turnserver) || { echo "needs coturn's turnserver"; exit 2; }
lan=${RELAY_IP:-$( (ipconfig getifaddr en0 || ipconfig getifaddr en1 || hostname -I | awk '{print $1}') 2>/dev/null | head -1)}
[ -n "$lan" ] || { echo "no LAN address for the TURN server (RELAY_IP=...)"; exit 2; }
export SDL_VIDEODRIVER=dummy SDL_JOYSTICK_HIDAPI=0 SDL_JOYSTICK_MFI=0 SDL_JOYSTICK_IOKIT=0
work=$(mktemp -d); trap 'kill $(jobs -p) 2>/dev/null; rm -rf "$work"' EXIT

one() { # CASE NUMBER
    local late= case=$1 host=${1%%:*} join=${1#*:} dir="$work/$2" turnPort=$((34000 + $2 * 10)) servicePort=$((35000 + $2 * 10)) code= bad=0
    mkdir -p "$dir/host" "$dir/join"
    "$turnserver" -n --listening-ip="$lan" --relay-ip="$lan" --listening-port="$turnPort" --lt-cred-mech --user=test:secret --realm=relay.test \
        --allow-loopback-peers --no-tls --no-cli --pidfile="$dir/pid" --min-port=$((50000 + $2 * 100)) --max-port=$((50099 + $2 * 100)) --log-file=stdout --verbose > "$dir/turn.log" 2>&1 &
    local turn=$!
    PORT=$servicePort node "$here/online/dev-service.mjs" > "$dir/service.log" 2>&1 &
    local service=$!
    sleep 1.5
    export MARE_NET_SERVICE="http://127.0.0.1:$servicePort" MARE_NET_RELAY="$lan:$((turnPort + 5)),$lan:$turnPort test secret"
    [ "$case" = late:on ] && late=14000 && host=on
    local -a common=(--roms "$roms" --software --mute --real-time --frames "$frames" --net-forward off --net-lan off --net-fake 40:15:3)
    MARE_NET_DIRECT_AFTER=$late "$build/$game" "${common[@]}" --saves "$dir/host" --settings "$dir/host/s.ini" --host $((36000 + $2 * 10)) --net-relay "$host" --net-hashes "$dir/host.txt" \
        --system 60:5:4 --system 150:5:16 --press 300:20:1 --press 400:9:16 > "$dir/host.log" 2>&1 &
    local h=$!
    for _ in $(seq 100); do code=$(grep -oE '[A-Z0-9]{3}-[A-Z0-9]{3}' "$dir/host.log" | head -1); [ -n "$code" ] && break; sleep 0.1; done
    "$build/$game" "${common[@]}" --saves "$dir/join" --settings "$dir/join/s.ini" --join "${code:-NONE}" --net-relay "$join" --net-hashes "$dir/join.txt" \
        --system 80:5:8 --system 170:5:32 --press 310:20:2 --press 420:9:32 > "$dir/join.log" 2>&1 || bad=1
    [ $bad = 0 ] || kill $h 2>/dev/null
    wait $h || bad=1
    kill $turn $service; wait $turn $service 2>/dev/null
    local lines told off left
    lines=$(wc -l < "$dir/host.txt" | tr -d ' ')
    off=$(cat "$dir/host.log" "$dir/join.log" | grep -c "off the relay")
    left=$(cat "$dir/host.log" "$dir/join.log" | sed -n 's/.*direct way found \([0-9]* ms\).*/\1/p' | paste -sd, -)
    told=$(grep -l "the match goes through a relay" "$dir/host.log" "$dir/join.log" | wc -l | tr -d ' ')
    if [ $bad = 1 ] || [ "$lines" -lt $((frames / 60 - 5)) ] || ! cmp -s "$dir/host.txt" "$dir/join.txt"; then
        echo "FAILED ($case): $lines hashes, or not alike"; grep "^online" "$dir/join.log" | tail -4
    elif [ "$case" = late:on ] && [ "$told" != 2 ]; then echo "FAILED ($case): did not begin on the relay"
    elif [ "$case" = late:on ] && ! grep -q "direct way found [0-9]\{4,\} ms" "$dir/host.log"; then echo "FAILED ($case): not moved in the middle of play ($left)"
    elif [[ "$case" = on:on || "$case" = late:on ]] && [ "$told" != 0 ] && [ "$off" = 0 ]; then echo "FAILED ($case): stayed on the relay with no need"
    elif [[ "$case" = *only* ]] && [ "$told" != 2 ]; then echo "FAILED ($case): $told of 2 sides know of the relay"
    elif [[ "$case" = *only* ]] && [ "$off" != 0 ]; then echo "FAILED ($case): left the relay"
    else echo "ok: $case: the same at $lines seconds; begun on the relay: $told of 2 sides${left:+; off it $left}"; fi
}
n=0; for case in $cases; do n=$((n + 1)); one "$case" $n > "$work/out$n" 2>/dev/null & runs="${runs:-} $!"; done
wait $runs
cat "$work"/out*
! grep -q FAILED "$work"/out*
