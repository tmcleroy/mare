#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of naomicomp; from cps2recomp.
#
# Online play through the relay (port/turn_client.h, port/netplay.h's RelaySocket), on this machine: a TURN server
# (coturn's turnserver, on this machine's LAN address so it can send to the internet's addresses too), the online
# service's loopback copy (online/dev-service.mjs) and two headless copies of the game joining by a code. Each side is
# `on` (the relay beside the direct addresses, the last resort) or `only` (--net-relay only: nothing directly once the
# relay is there, as on a network that lets nothing else through). Each case must make the match, play it with every
# packet late (50 ms, give or take 25) and one in twenty lost, and the two hash logs agree; a side `only` must have
# sent through the TURN server, and both sides must know the match goes through a relay; `on:on` must not use it. Each
# side is given a server that never answers first (a port its network doesn't let through, as it were), and must go on
# to the real one. A side `slow` is behind a router that lets in only those it has sent to, and hears what comes straight 50
# ms late and what the relay passes on 30 (NAOMICOMP_NET_WAYS): the relay is the faster way, both are heard in the
# handshake, and it must go on all the same. A side `deaf` never hears anything straight, though the other hears it: the
# relay it is.
#
#   GAME=<id> ROMS=<folder of sets> [CASES="on:only only:on only:only on:on slow:slow slow:on on:slow on:deaf deaf:on"] tools/check_relay.sh [FRAMES]
#
# Needs coturn (brew install coturn, apt install coturn), Node.js 22 and the game's headless runner built
# (build/<id>/naomi-headless). The STUN servers on the internet are asked as in a real match.
set -u
GAME=${GAME:?which game: GAME=<id>}
ROMS=${ROMS:?the folder of sets: ROMS=<folder>}
FRAMES=${1:-1200}
CASES=${CASES:-"on:only only:on only:only on:on slow:slow slow:on on:slow on:deaf deaf:on"}
cd "$(dirname "$0")/.."
headless=${HEADLESS:-build/$GAME/naomi-headless}
[ -x "$headless" ] || { echo "no $headless: build it first"; exit 2; }
turnserver=$(command -v turnserver || ls /opt/homebrew/opt/coturn/bin/turnserver 2>/dev/null) || { echo "needs coturn's turnserver"; exit 2; }
lan=${RELAY_IP:-$( (ipconfig getifaddr en0 || ipconfig getifaddr en1 || hostname -I | awk '{print $1}') 2>/dev/null | head -1)}
[ -n "$lan" ] || { echo "no LAN address for the TURN server (RELAY_IP=...)"; exit 2; }
work=$(mktemp -d "${TMPDIR:-/tmp}/naomicomp-relay.XXXXXX")
# (KEEP=1: the logs kept, and where said)
trap 'kill $(jobs -p) 2>/dev/null; if [ "${KEEP:-}" = 1 ]; then echo "logs: $work"; else rm -rf "$work"; fi' EXIT
turnPort=$((34000 + RANDOM % 1000)) servicePort=$((35000 + RANDOM % 1000)) deadPort=$((37000 + RANDOM % 1000))
status=0
for case in $CASES; do
    hostMode=${case%%:*} joinMode=${case#*:}
    dir="$work/$hostMode-$joinMode"
    mkdir -p "$dir"
    "$turnserver" -n --listening-ip="$lan" --relay-ip="$lan" --listening-port="$turnPort" --lt-cred-mech --user=test:secret \
        --realm=relay.test --allow-loopback-peers --no-tls --min-port=50000 --max-port=50200 --log-file=stdout --verbose \
        > "$dir/turn.log" 2>&1 &
    turn=$!
    PORT=$servicePort node online/dev-service.mjs > "$dir/service.log" 2>&1 &
    service=$!
    sleep 1.5
    export NAOMICOMP_NET_SERVICE="http://127.0.0.1:$servicePort" NAOMICOMP_NET_RELAY="$lan:$deadPort,$lan:$turnPort test secret"
    side() { # NAME MODE SEED PLAYERS, then more arguments
        local name=$1 mode=$2 seed=$3 players=$4; shift 4
        local ways=
        [ "$mode" = slow ] && mode=on ways="50 30 nat"
        [ "$mode" = deaf ] && mode=on ways="999999999 0"
        NAOMICOMP_NET_WAYS=$ways timeout 300 "$headless" --game "games/$GAME/game.cfg" --roms "$ROMS" --frames "$FRAMES" --hash-log "$dir/$name.txt" \
            --random "$seed:200:$players" --net-relay "$mode" --net-forward off --net-fake 50:25:5 --net-name "$name" "$@" \
            2> "$dir/$name.err"
    }
    side host "$hostMode" 11 1 --coin 100 --host $((36000 + RANDOM % 1000)) &
    host=$!
    code=
    for _ in $(seq 150); do
        code=$(grep -o "the match's code is [A-Z0-9-]*" "$dir/host.err" 2>/dev/null | awk '{print $5}')
        [ -n "$code" ] && break
        sleep 0.1
    done
    if [ -z "$code" ]; then
        echo "FAILED ($case): the host had no code"; status=1
    else
        side join "$joinMode" 12 2 --join "$code" &
        join=$!
        wait "$host"; hostExit=$?
        wait "$join"; joinExit=$?
        shared=$(( $(wc -l < "$dir/host.txt") < $(wc -l < "$dir/join.txt") ? $(wc -l < "$dir/host.txt") : $(wc -l < "$dir/join.txt") ))
        relayed=$(grep "peer usage" "$dir/turn.log" | sed 's/.*rp=\([0-9]*\).*sp=\([0-9]*\).*/\1 \2/' | awk '{s += $1 + $2} END {print s + 0}')
        grep -h "^online: the other side is reached" "$dir/host.err" "$dir/join.err" | sed 's/^/  /'
        if [ "$hostExit" != 0 ] || [ "$joinExit" != 0 ]; then
            echo "FAILED ($case): the host ended $hostExit, the joiner $joinExit: $(grep -h '^online: ' "$dir/join.err" | tail -1)"; status=1
        elif [ "$shared" -lt $((FRAMES * 9 / 10)) ]; then
            echo "FAILED ($case): only $shared frames hashed on both sides"; status=1
        elif ! diff <(head -"$shared" "$dir/host.txt") <(head -"$shared" "$dir/join.txt") > /dev/null; then
            echo "FAILED ($case): the hash logs differ"; status=1
        elif ! grep -q "trying the next" "$dir/host.err" || ! grep -q "trying the next" "$dir/join.err"; then
            echo "FAILED ($case): a side did not go on from the server that never answers"; status=1
        elif [[ "$case" = *deaf* ]] && ! grep -q "online: the match goes through a relay" "$dir/host.err" "$dir/join.err"; then
            echo "FAILED ($case): neither side said the match went through the relay"; status=1
        elif [[ "$case" = *slow* || "$case" = *deaf* ]]; then
            echo "ok: host $hostMode, joiner $joinMode: $shared frames the same"
        elif [ "$case" != on:on ] && [ "$relayed" -lt $((FRAMES / 4)) ]; then
            echo "FAILED ($case): only $relayed packets went through the relay"; status=1
        elif [ "$case" != on:on ] && ! grep -q "online: the match goes through a relay" "$dir/host.err"; then
            echo "FAILED ($case): the host did not know the match went through the relay"; status=1
        elif [ "$case" != on:on ] && ! grep -q "online: the match goes through a relay" "$dir/join.err"; then
            echo "FAILED ($case): the joiner did not know the match went through the relay"; status=1
        elif [ "$case" = on:on ] && grep -q "online: the match goes through a relay" "$dir/host.err" "$dir/join.err"; then
            echo "FAILED ($case): a match that can be made directly went through the relay"; status=1
        else
            echo "ok: host $hostMode, joiner $joinMode: $shared frames the same, $relayed packets through the relay"
        fi
    fi
    kill "$turn" "$service" 2>/dev/null
    wait "$turn" "$service" 2>/dev/null
done
exit $status
