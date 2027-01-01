#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# Online play on every stage, with no window: a play of games/<id>/plays.txt that comes by all the stages is run once and the board
# kept on each; from there every frame is run first with other controls and put back (rollback), and two copies play each other
# over a made-up bad line. The game must be the same at every state, and on both sides.
#   boards/model2/checks/stages.sh BUILD_FOLDER GAME ROMS PLAY STAGE_ADDRESS PART_ADDRESS PART TWO_ADDRESS [ADDRESS:BYTES:VALUE...]
#   (the round's part when fighting; two people when TWO is not 0; numbers to put in each kept board: full health)
#   vf2: boards/model2/checks/stages.sh build/model2 vf2 ../model2-roms two1 500064 500030 9 500056 510B2C:2:220 512B2C:2:220
#   JOBS=2 (stages at once)   FRAMES=1500 (of the online match)   FAKE=40:8:1 (ms each way, ms, lost in a hundred)   SHOTS=FOLDER
set -eu
export SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy SDL_JOYSTICK_HIDAPI=0 SDL_JOYSTICK_MFI=0 SDL_JOYSTICK_IOKIT=0
if [ "$1" = --one ]; then
    build=$2 game=$3 roms=$4 work=$5 stage=$6 frames=${FRAMES:-1500}
    # Both hands at random: SEED FRAMES
    play() {
        awk -v seed="$1" -v until="$2" 'BEGIN {
            srand(seed); split("0 1 2 4 8 5 6 9 10", ways, " ")
            for (f = 10; f < until; f += n) { n = 4 + int(rand() * 20); printf "--press %d:%d:%d ", f, n, ways[1 + int(rand() * 9)] + 16 * int(rand() * 8) }
        }'
    }
    side() {
        name=$stage-$1; shift
        mkdir -p "$work/$name"
        "$build/$game" --roms "$roms" --software --mute --load-state "$work/$stage.state" --saves "$work/$name" --settings "$work/$name/settings.ini" "$@" > "$work/$name.log" 2>&1 ||
            { echo "stage $stage: $name"; tail -5 "$work/$name.log"; return 1; }
    }
    # shellcheck disable=SC2046
    side plain --frames 600 --state-log "$work/$stage-plain.txt" $(play "$stage" 600) & a=$!
    # shellcheck disable=SC2046
    side back --frames 600 --rollback-test --state-log "$work/$stage-back.txt" $(play "$stage" 600) & b=$!
    wait $a; wait $b
    states=$(wc -l < "$work/$stage-plain.txt" | tr -d ' ')
    [ "$states" -ge 500 ] || { echo "stage $stage: only $states states"; exit 1; }
    cmp "$work/$stage-plain.txt" "$work/$stage-back.txt" || { echo "stage $stage: rollback changes the game"; exit 1; }
    net="--real-time --net-service off --net-lan off --net-forward off --net-fake ${FAKE:-40:8:1} --frames $frames"
    port=$((7950 + stage)) shot=$((frames - 400))
    # shellcheck disable=SC2046,SC2086
    side host $net --host $port --net-hashes "$work/$stage-host.txt" ${SHOTS:+--shot "$shot:$SHOTS/stage$stage-host.png"} $(play $((stage + 100)) "$frames") & a=$!
    sleep 1
    # shellcheck disable=SC2046,SC2086
    side join $net --join 127.0.0.1:$port --net-hashes "$work/$stage-join.txt" ${SHOTS:+--shot "$shot:$SHOTS/stage$stage-join.png"} $(play $((stage + 200)) "$frames") & b=$!
    wait $a; wait $b
    seconds=$(wc -l < "$work/$stage-host.txt" | tr -d ' ')
    [ "$seconds" -ge $((frames / 60 - 6)) ] || { echo "stage $stage: only $seconds seconds online"; tail -4 "$work/$stage-host.log"; exit 1; }
    cmp "$work/$stage-host.txt" "$work/$stage-join.txt" || { echo "stage $stage: the two sides differ"; exit 1; }
    echo "stage $stage: rollback the same at $states states, online at $seconds seconds ($(grep '^online: frame' "$work/$stage-join.log" | tail -1 | sed 's/^online: frame [0-9]*, //'))"
    exit 0
fi
build=$1 game=$2 roms=$3 name=$4 stage=$5 part=$6 fighting=$7 two=$8; shift 8
with=; for w in "$@"; do with="$with --saved-with $w"; done
work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
line=$(sed -n "s/^$name //p" "games/$game/plays.txt")
# shellcheck disable=SC2086
"$build/checks/$game-headless" --game "games/$game/game.cfg" --roms "$roms" --no-picture $line --watch "$stage:1" --watch "$part:1" --watch "$two:1" > "$work/watch.txt"
# (each stage's first round between two people, its first second over: the match is all to come)
saves=$(awk -v fighting="$fighting" -v stage="00$stage:" -v part="00$part:" -v two="00$two:" -v work="$work" '{ a = $2 ":" }
    a == stage { s = $4 } a == two { t = $4 } a == part && $4 == fighting && t && !(s in at) { at[s] = $1 + 60 }
    END { for (s in at) printf "--save-state %d:%s/%d.state ", at[s], work, s }' "$work/watch.txt")
# shellcheck disable=SC2086
"$build/checks/$game-headless" --game "games/$game/game.cfg" --roms "$roms" --no-picture $line $saves $with > /dev/null
for s in "$work"/*.state; do basename "$s" .state; done | sort -n | xargs -P "${JOBS:-2}" -n 1 nice "$0" --one "$build" "$game" "$roms" "$work"
echo "$game: online on $(ls "$work"/*.state | wc -l | tr -d ' ') stages: the same"
