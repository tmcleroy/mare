#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# Games played to their endings by a scripted hand (boards/zn/checks/playthrough.cpp): with their practice tools, or, the fighting games, by a
# hand that wins its fights, with another character each time.
#   tools/playthrough.sh survey|find|fit|check BUILD_FOLDER ROMS GAME...      (MINUTES=35 of play, SEEDS, JOBS=3, OUT=work/playthrough)
#   survey  the translated game: how much of it ran translated, and 60 pictures (OUT/<id>-<seed>/), to see how far the hand came
#   find    what of the program runs in the same play, noted beside the explorer's lists (work/<id>/found-p<seed>.txt); then
#           SEEDS= tools/explore.sh translates it all again
#   fit     the translated game in the same play: routines that stood in the memory otherwise than translated (work/<id>/found-m<seed>.txt),
#           which more finding can't tell; then translate again
#   check   translated against interpreted: every frame the same, with a hand `find` has not seen
# A game's own words for it are in game.cfg: `playthrough = --toward right ...`
set -eu
if [ "$1" = --one ]; then
    what=$2 build=$3 roms=$4 game=${5%:*} seed=${5#*:}
    coin=$(sed -n 's/^check_coin = //p' "games/$game/game.cfg"); coin=${coin:-900}
    more=$(sed -n 's/^playthrough = //p' "games/$game/game.cfg")
    frames=$((coin + MINUTES * 3600)) from=$((coin - 40)) to=$OUT/$game-$seed
    MARE_CLOCK=1798000000; export MARE_CLOCK
    mkdir -p "$to"
    # (every third hand plays without the tools, on credits alone: being hit, losing ships and going on have code of their own)
    tools="--tool all=1"; [ $((seed % 3)) != 0 ] || tools=
    if grep -q "fight::" "games/$game/src/features.cpp"; then
        tools="--win ${WIN:-6} --turns $((seed * 3))"; [ $((seed % 3)) != 0 ] || tools="--win 0 --turns $seed"
        # (Tekken Tag Tournament has the switch from Tekken 3's tekken.h)
        ! grep -rq '"every_character"\|#include .*tekken3/src/tekken.h' "games/$game/src" || tools="$tools --tool every_character=1"
    fi
    play() { program=$1; shift; "$build/checks/$game-$program" "$roms" --frames "$frames" --from "$from" --seed "$seed" $tools $more "$@"; }
    shares() { sed -n 's/^clocks: //p; s/^sound clocks: \(.*\)/its sound processor \1/p; s/^effects: \(.*\)/its effects chip: \1/p' "$1" | tr '\n' ';'; }
    case $what in
    survey) play play --shots "$((MINUTES * 60)):$to/" > "$to/log" 2>&1 || { echo "survey $game $seed: FAILED: $(tail -1 "$to/log")"; exit 0; }
        echo "survey $game $seed: $MINUTES minutes: $(shares "$to/log")"; sed -n 's/^frames: /    a frame took /p' "$to/log"
        # (a game that waits for ever: Psyvariar: Revision did, for a card it could not write to)
        still=$(cksum "$to"/*.png | cut -d' ' -f1 | uniq -c | sort -rn | awk 'NR == 1 { print $1 }')
        [ "$still" -lt 4 ] || echo "    STANDS STILL: $still pictures in a row are the same" ;;
    find) list=work/$game/found-p$seed.txt
        play play-explore --explore "$list.new" > "$to/log" 2>&1 || { echo "find $game $seed: FAILED: $(tail -1 "$to/log")"; exit 0; }
        for part in "" .z80 .z80.bin .mn10200 .h8 .c76 .m68k .tms; do [ ! -e "$list.new$part" ] || mv "$list.new$part" "$list$part"; done
        echo "find $game $seed: $(sed -n 's/ found$//p' "$to/log")" ;;
    fit) list=work/$game/found-m$seed.txt
        play play --missed "$list.new" > "$to/log" 2>&1 || { echo "fit $game $seed: FAILED: $(tail -1 "$to/log")"; exit 0; }
        # (kept and added to: once translated they are missed no more)
        cat "$list" "$list.new" 2>/dev/null | sort -u > "$list.all"; mv "$list.all" "$list"; rm -f "$list.new"
        echo "fit $game $seed: $(grep "otherwise" "$to/log"): $(shares "$to/log")" ;;
    check) play play-plain --hash-log "$to/plain" > "$to/plain.log" 2>&1 & a=$!
        play play --hash-log "$to/native" > "$to/log" 2>&1 || true
        wait $a || true
        if [ -s "$to/native" ] && cmp -s "$to/plain" "$to/native"; then
            echo "check $game $seed: the same at $(wc -l < "$to/native" | tr -d ' ') frames: $(shares "$to/log")"
        else
            echo "check $game $seed: DIFFERS: $(diff "$to/plain" "$to/native" | sed -n '2p;/^>/{p;q;}' | tr '\n' ' ')"
        fi
        rm -f "$to/plain" "$to/native" ;;
    esac
    exit 0
fi
what=$1 build=$2 roms=$3; shift 3
case $what in survey) seeds=1 program=play ;; find) seeds="1 2 3" program=play-explore ;; fit) seeds="1 2 3" program=play ;; check) seeds=98 program="play play-plain" ;; *) echo "survey, find, fit or check"; exit 2 ;; esac
MINUTES=${MINUTES:-35} OUT=${OUT:-work/playthrough}; export MINUTES OUT
cmake -S . -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release > /dev/null 2>&1
cmake --build "$build" --target $(for g in "$@"; do for p in $program; do echo "$g-$p"; done; done) > "$build/playthrough.log" 2>&1 || { grep -m5 -A4 error "$build/playthrough.log"; exit 1; }
for game in "$@"; do for seed in ${SEEDS:-$seeds}; do echo "$game:$seed"; done; done | xargs -n 1 -P "${JOBS:-3}" "$0" --one "$what" "$build" "$roms"
