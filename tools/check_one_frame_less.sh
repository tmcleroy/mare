#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# One frame less (runtime/features.cpp) changes only when a picture is shown: a game played twice with the same made-up
# controls, without it and with it. The board's state is to be the same after every frame, and each picture shown with it the one
# shown a frame later without. One the board draws as it shows it (some fades and films) comes when it does without: those are
# counted apart. Any other picture fails.
#   BIN=<folder of the programs> tools/check_one_frame_less.sh ROMS GAME [FRAMES]
#   FEATURE=draw_at_once ...          Draw at once: each picture the one shown two frames later without
#   PRESS="--press 2160:6:0x10 ..."   other controls; SYSTEM="--system 1900:5:0x04 ..." other coins and starts
# The coins and Start come at the game's own time (game.cfg's check_coin), and pictures are counted from a little after (FROM=).
set -u
export SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy SDL_JOYSTICK_HIDAPI=0 SDL_JOYSTICK_MFI=0 SDL_JOYSTICK_IOKIT=0
export MARE_CLOCK="${MARE_CLOCK:-1700000000}" # (a System 12 board starts at the time of day: the same one for both runs)
ROMS=$1 GAME=$2 FEATURE=${FEATURE:-one_frame_less}
[ "$FEATURE" = draw_at_once ] && AHEAD=2 || AHEAD=1
C=$(sed -n 's/^check_coin = //p' "$(dirname "$0")/../games/$GAME/game.cfg")
C=${C:-1650}
FRAMES=${3:-$((C + 1900))} FROM=${FROM:-$((C + 200))}
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
SYSTEM=${SYSTEM:-"--system $((C - 40)):5:0x04 --system $C:5:0x04 --system $((C + 40)):6:0x10"}
if [ -z "${PRESS:-}" ]; then
    PRESS=
    f=$((C + 100))
    while [ "$f" -lt "$FRAMES" ]; do
        PRESS="$PRESS --press $f:6:0x10 --press $((f + 20)):14:0x08 --press $((f + 45)):8:0x24"
        f=$((f + 70))
    done
fi
play() {
    mkdir -p "$OUT/$1"
    # shellcheck disable=SC2086
    MARE_SHOWN_LOG="$OUT/$1.shown" "${BIN:?the folder of the programs}/$GAME" --roms "$ROMS" --software --mute --saves "$OUT/$1" \
        --settings "$OUT/$1/s.ini" --frames "$FRAMES" $SYSTEM $PRESS --features "$2" --state-log "$OUT/$1.states" > "$OUT/$1.log" 2>&1 ||
        { echo "$GAME: does not run"; tail -3 "$OUT/$1.log"; exit 1; }
}
play off "-$FEATURE,-run_ahead" & a=$!
play on "$FEATURE,-run_ahead" & b=$!
wait $a || exit 1
wait $b || exit 1
[ -z "${KEEP:-}" ] || { mkdir -p "$KEEP/$GAME"; cp "$OUT"/*.shown "$OUT"/*.states "$OUT"/*.log "$KEEP/$GAME/"; }
cmp -s "$OUT/off.states" "$OUT/on.states" && [ -s "$OUT/on.states" ] || { echo "FAIL $GAME: the game played another way"; exit 1; }
awk -v from="$FROM" -v game="$GAME" -v ahead="$AHEAD" '
    FNR == NR { plain[$1] = $2; next }
    $1 >= from && ($1 + ahead) in plain && ($1 in plain) {
        n++
        if (plain[$1] != plain[$1 + ahead]) { moved++; if ($2 == plain[$1 + ahead]) sooner++ }
        if ($2 != plain[$1 + ahead]) {
            if (ahead == 2 && ($1 + 3) in plain && $2 == plain[$1 + 3]) more++ # (a game with a picture every other frame)
            else if ($2 == plain[$1] || $2 == plain[$1 + 1]) late++
            else { wrong++; if (wrong <= 3) at = at " " $1 }
        }
    }
    END {
        bad = wrong || !(sooner + more)
        printf "%s %s: %d pictures, %d new ones: %d %s sooner,%s %d less soon; %d that the board does not show%s\n",
            bad ? "FAIL" : "ok", game, n, moved, sooner, (ahead == 2 ? "two frames" : "a frame"), (more ? " " more " three," : ""), late, wrong, wrong ? " (from frame" at ")" : ""
        exit bad ? 1 : 0
    }' "$OUT/off.shown" "$OUT/on.shown"
