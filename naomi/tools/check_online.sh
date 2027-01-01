#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of naomicomp; from cps2recomp.
#
# Online play (port/netplay.h) between two headless copies of the game on this machine: one hosts, the other joins it,
# each with made-up play for its own player, every packet late (50 ms, give or take 25) and one in twenty lost
# (--net-fake), so that guesses go wrong and frames are rolled back. Each writes a frame's state hash once it has both
# players' real controls (--hash-log); the two logs must be the same, and neither may stop on a desync.
#
# CODE=1: the joining side joins by the match's code, through the online service's loopback copy
# (online/dev-service.mjs, Node.js 22), as from the launcher: the STUN servers on the internet are asked, the home
# router is asked for a forward (taken away at the end), and the relay is asked for (the loopback service has none).
# Otherwise it joins 127.0.0.1 with the service off.
#
# FIRST_TO=3|5|10: a set (port/first_to.h), the host's choice, the joining side asking for none: free play on, both
# players' made-up play from frame 600 on; each side's score lines must be the same, and the set must end on both with
# the same winner (FRAMES: as many as it takes; 150000 unless said). WATCH=1: a viewer too (--watch, the host with
# --net-spectators), come WATCH_AFTER seconds after the match began, or once the host is at frame WATCH_FROM: its
# frames' hashes must be the host's, and with FIRST_TO the score it counts the players' (from the host's score when
# it came in). NAOMICOMP_SET_LOG=1: each side's log also says
# each confirmed frame's match result and versus when either changes.
#
# HOST_FEATURES, JOIN_FEATURES: features each side has on (the host's are the match's, where they change play).
#
# HOST_ARGS, JOIN_ARGS: more arguments for each side (--net-delay N, its own input delay; --press; --ask FRAME:N, 1 a rematch,
# 2 characters picked again; --train-online FRAME, the host's: training together, every option on). RANDOM_FROM=N: the
# made-up play from frame N on (200 unless said). WATCH_GAME=build/<id>/<id>: the viewer is the window
# program (hidden), as a player's is, with WATCH_ARGS more arguments; it says how many frames it showed ahead (none, if right). AGAIN=N: the board must have been put back N times on both sides, in the same frames.
#
#   GAME=<id> ROMS=<folder of sets> [CODE=1] [FIRST_TO=3|5|10] [WATCH=1] tools/check_online.sh [FRAMES]
#
# The game's headless runner built (build/<id>/naomi-headless) with its translation. FRAMES: 1500 unless said.
set -u
GAME=${GAME:?which game: GAME=<id>}
ROMS=${ROMS:?the folder of sets: ROMS=<folder>}
first_to=${FIRST_TO:-}
case "$first_to" in ""|3|5|10) ;; *) echo "FIRST_TO must be 3, 5 or 10"; exit 1 ;; esac
FRAMES=${1:-$([ -n "$first_to" ] && echo 150000 || echo 1500)}
cd "$(dirname "$0")/.."
headless=${HEADLESS:-build/$GAME/naomi-headless}
[ -x "$headless" ] || { echo "no $headless: build it first"; exit 2; }
work=$(mktemp -d "${TMPDIR:-/tmp}/naomicomp-online.XXXXXX")
# (KEEP=1: the logs kept, and where said)
trap 'kill $(jobs -p) 2>/dev/null; if [ "${KEEP:-}" = 1 ]; then echo "logs: $work"; else rm -rf "$work"; fi' EXIT
port=$((36000 + RANDOM % 1000))
hostFeatures=() joinFeatures=() hostWatch=()
coin=(--coin 100); [ "${NO_COIN:-}" = 1 ] && coin=() # (NO_COIN=1: free play alone gives the credits)
if [ -n "${HOST_FEATURES:-}${JOIN_FEATURES:-}" ]; then
    # (the headless runner runs a game's own code only where it is given features: both sides are given some)
    hostFeatures=(--features "${HOST_FEATURES:-fps_counter=0}") joinFeatures=(--features "${JOIN_FEATURES:-fps_counter=0}")
fi
if [ -n "$first_to" ]; then
    choice=1; [ "$first_to" = 5 ] && choice=2; [ "$first_to" = 10 ] && choice=3
    hostFeatures=(--features "free_play,online_first_to=$choice")
    joinFeatures=(--features "online_first_to=0") # (the host's is the match's)
fi
[ "${WATCH:-}" = 1 ] && hostWatch=(--net-spectators)
side() { # NAME SEED PLAYERS, then more arguments
    local name=$1 seed=$2 players=$3; shift 3
    timeout "${TIMEOUT:-$([ -n "$first_to" ] && echo 3000 || echo 300)}" "$headless" --game "games/$GAME/game.cfg" --roms "$ROMS" \
        --frames "$FRAMES" --hash-log "$work/$name.txt" --random "$seed:$([ -n "$first_to" ] && echo 600 || echo "${RANDOM_FROM:-200}"):$players" \
        --net-fake 50:25:5 --net-name "$name" "$@" $([ "$name" = host ] && echo "${HOST_ARGS:-}" || echo "${JOIN_ARGS:-}") 2> "$work/$name.err"
}
watcher() { # (WATCH=1: a viewer, come once the host's match has gone on a while: its frames are the host's)
    [ "${WATCH:-}" = 1 ] || return 0
    for _ in $(seq 600); do grep -q "the match is on" "$work/host.err" 2>/dev/null && break; sleep 0.1; done
    if [ -n "${WATCH_FROM:-}" ]; then
        until [ "$(wc -l < "$work/host.txt" 2>/dev/null || echo 0)" -ge "$WATCH_FROM" ]; do kill -0 $$ && sleep 0.5; done
    else
        sleep "${WATCH_AFTER:-20}"
    fi
    # (WATCH_GAME: the window program as the viewer, hidden, with its own settings, in place of the headless one)
    local program=("$headless")
    [ -n "${WATCH_GAME:-}" ] && program=(env NAOMICOMP_HIDDEN_WINDOW=1 NAOMICOMP_AHEAD_LOG=1 "$WATCH_GAME" --mute --settings "$work/watch.ini" --saves "$work/watch.saves")
    timeout 3000 "${program[@]}" --game "games/$GAME/game.cfg" --roms "$ROMS" --frames "$FRAMES" --hash-log "$work/watch.txt" \
        --net-fake 50:25:5 --net-name watch ${WATCH_ARGS:-} "$@" 2> "$work/watch.err"
}
if [ "${CODE:-}" = 1 ]; then
    servicePort=$((35000 + RANDOM % 1000))
    PORT=$servicePort node online/dev-service.mjs > "$work/service.log" 2>&1 &
    sleep 1.5
    export NAOMICOMP_NET_SERVICE="http://127.0.0.1:$servicePort"
    side host 11 1 ${coin[@]+"${coin[@]}"} ${hostFeatures[@]+"${hostFeatures[@]}"} ${hostWatch[@]+"${hostWatch[@]}"} --host "$port" &
    host=$!
    code=
    for _ in $(seq 900); do # (a busy machine takes its time to start)
        code=$(grep -o "the match's code is [A-Z0-9-]*" "$work/host.err" 2>/dev/null | awk '{print $5}')
        [ -n "$code" ] && break
        sleep 0.1
    done
    [ -n "$code" ] || { echo "FAILED: the host had no code"; cat "$work/host.err"; pkill -P "$host"; exit 1; }
    side join 12 2 ${joinFeatures[@]+"${joinFeatures[@]}"} --join "$code" &
    join=$!
    watcher ${joinFeatures[@]+"${joinFeatures[@]}"} --watch "$code" &
else
    side host 11 1 ${coin[@]+"${coin[@]}"} ${hostFeatures[@]+"${hostFeatures[@]}"} ${hostWatch[@]+"${hostWatch[@]}"} --host "$port" --net-service off &
    host=$!
    sleep 1
    side join 12 2 ${joinFeatures[@]+"${joinFeatures[@]}"} --join "127.0.0.1:$port" --net-service off &
    join=$!
    watcher ${joinFeatures[@]+"${joinFeatures[@]}"} --watch "127.0.0.1:$port" --net-service off &
fi
watch=$!
wait "$host"; hostExit=$?
wait "$join"; joinExit=$?
wait "$watch"; watchExit=$?
shared=$(( $(wc -l < "$work/host.txt") < $(wc -l < "$work/join.txt") ? $(wc -l < "$work/host.txt") : $(wc -l < "$work/join.txt") ))
grep -h "^online: the other side is reached\|^online: the router\|^online: no forward\|^online: no relay\|^online: relay address\|^online: the network" \
    "$work/host.err" "$work/join.err" | sed 's/^/  /'
if [ "$hostExit" != 0 ] || [ "$joinExit" != 0 ]; then
    echo "FAILED: the host ended $hostExit, the joiner $joinExit"; tail -3 "$work/host.err" "$work/join.err"; exit 1
elif [ "$shared" -lt "$([ -n "$first_to" ] && echo 1000 || echo $((FRAMES * 9 / 10)))" ]; then
    echo "FAILED: only $shared frames hashed on both sides"; exit 1
elif ! diff <(head -"$shared" "$work/host.txt") <(head -"$shared" "$work/join.txt") > /dev/null; then
    echo "FAILED: the hash logs differ"; exit 1
fi
if [ -n "$first_to" ]; then
    for name in host join; do
        grep -q "^online: set format FT$first_to" "$work/$name.err" || { echo "FAILED: $name did not play an FT$first_to set"; exit 1; }
        grep "^online: set FT" "$work/$name.err" > "$work/$name.scores"
        # (the line's frames and time are each side's own: only the winner and score compared)
        grep -oE "^online: Player [12] wins the FT$first_to set \([0-9]+-[0-9]+\)" "$work/$name.err" | head -1 > "$work/$name.won"
        [ -s "$work/$name.won" ] || { echo "FAILED: the set did not end on $name ($(tail -1 "$work/$name.scores"))"; exit 1; }
    done
    cmp -s "$work/host.scores" "$work/join.scores" || { echo "FAILED: the two sides' scores differ"; diff "$work/host.scores" "$work/join.scores" | head; exit 1; }
    cmp -s "$work/host.won" "$work/join.won" || { echo "FAILED: the two sides' winners differ"; exit 1; }
    sed 's/^/  /' "$work/host.scores"
    echo "  $(cat "$work/host.won")"
fi
if [ -n "${AGAIN:-}" ]; then
    for name in host join; do
        grep "^online: again: .* player 0," "$work/$name.err" > "$work/$name.again"
        [ "$(wc -l < "$work/$name.again")" -eq "$AGAIN" ] || { echo "FAILED: $name went back $(wc -l < "$work/$name.again") times, not $AGAIN"; grep "^online: again" "$work/$name.err"; exit 1; }
    done
    cmp -s "$work/host.again" "$work/join.again" || { echo "FAILED: the two sides went back in different frames"; exit 1; }
    sed 's/^/  /' "$work/host.again"
fi
if [ "${WATCH:-}" = 1 ]; then
    grep -q "^online: spectating from frame" "$work/watch.err" || { echo "FAILED: the viewer did not start ($watchExit)"; tail -3 "$work/watch.err"; exit 1; }
    from=$(head -1 "$work/watch.txt" | awk '{print $1}')
    seen=$(join <(sort "$work/host.txt") <(sort "$work/watch.txt") | awk '$2 != $3' | wc -l)
    both=$(join <(sort "$work/host.txt") <(sort "$work/watch.txt") | wc -l)
    grep -h "^online: spectating\|^online: set FT\|^online: The match ended\|^online: Watching came apart" "$work/watch.err" | sed 's/^/  viewer: /'
    if [ "$((seen))" != 0 ] || [ "$((both))" -lt 600 ] || grep -q "came apart" "$work/watch.err"; then
        echo "FAILED: the viewer's hashes: $seen of $both frames differ from the host's (it started at frame $from)"; exit 1
    fi
    if [ -n "$first_to" ]; then
        # (the viewer's score lines, once it came in, are the host's same lines)
        grep "^online: set FT" "$work/watch.err" > "$work/watch.scores" || true
        while read -r line; do grep -qxF "$line" "$work/host.scores" || { echo "FAILED: the viewer counted '$line'"; exit 1; }; done < "$work/watch.scores"
    fi
    echo "ok: the viewer, from frame $from, had the host's hashes on $((both)) frames"
    grep "^run-ahead: frames shown" "$work/watch.err" | sed 's/^/  viewer: /' || true
fi
echo "ok: $shared frames the same on both sides ($(grep -o '[0-9]* rollbacks, [0-9]* frames run again' "$work/join.err" | tail -1))"
