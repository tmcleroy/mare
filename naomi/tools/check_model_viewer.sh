#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of naomicomp; from neogecomp.
# The model viewer (runtime/model.h): each character reached and run through every animation it has, one after another,
# until the list comes round to its first; then an animation saved whole. It fails if the round is not reached or is lost on
# the way (the game began again), if the list never comes round, if animations have nothing drawn, or if nothing is saved.
# The headless runner's build (cmake -DGAME=<id>, target naomi-headless), four at a time (JOBS=n: n).
#   tools/check_model_viewer.sh GAME ROMS HEADLESS [CHARACTERS [FRAMES]]
# (CHARACTERS: how many the game has; without it, as many as the program says. FRAMES: where a run is given up, 60000. It
# ends by itself once the list has come round. FIRST=n: from character n on; EMPTY=n: how many animations may have nothing
# drawn, 1: a few games keep some that are only a sound or a place)
cd "$(dirname "$0")/.." || exit 1
usage="usage: tools/check_model_viewer.sh GAME ROMS HEADLESS [CHARACTERS [FRAMES]]"
GAME=${1:?$usage} ROMS=${2:?$usage} RUN=${3:?$usage}
[ -x "$RUN" ] || { echo "check_model_viewer.sh: no program at $RUN"; exit 2; }
COUNT=${4:-$("$RUN" --viewer-characters)}
[ "${COUNT:-0}" -gt 0 ] || { echo "check_model_viewer.sh: $GAME has no model viewer"; exit 2; }
FRAMES=${5:-60000}
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
export GAME ROMS RUN FRAMES out EMPTY
cat > "$out/one.sh" <<'EOF'
c=$1 log="$out/$1.log"
NAOMICOMP_REPORT_MODEL=1 "$RUN" --game "games/$GAME/game.cfg" --roms "$ROMS" --viewer --saves "$out/$c" --frames "$FRAMES" --no-draw \
    --features "free_play,model_character=$c,model_background=$c,model_all" > "$log" 2> "$out/$c.err"
# (an animation shown for more than two frames with nothing drawn in any: an effect may have a frame with nothing)
said=$(awk '/^model: [A-Z][0-9]/{n++; if ($3 > 2 && $4 >= $3) {empty++; names = names " " $2}} END {print n + 0, empty + 0 names}' "$log")
count=${said%% *} rest=${said#* }
empty=${rest%% *}
saved=$(find "$out/$c" -name '*.gif' 2>/dev/null | wc -l | tr -d ' ')
why=
if ! grep -q '^viewer: there' "$out/$c.err"; then
    why="the round was not reached"
elif grep -q '^model: lost' "$log"; then
    why="the round lost, after $(awk '/^model: [A-Z][0-9]/{last = $2} END {print last}' "$log")"
elif ! grep -q '^model: round' "$log"; then
    why="the list did not come round in $FRAMES frames"
fi
[ "$count" -ge 10 ] || why="$why; few animations"
[ "$empty" -le "${EMPTY:-1}" ] || why="$why; nothing drawn in $empty:${rest#"$empty"}"
[ "$saved" = 1 ] || why="$why; not saved"
if [ -z "$why" ]; then
    echo "character $c: ok ($count animations, $empty with nothing drawn)"
else
    echo "character $c: FAIL ($count animations: ${why#; })"
fi
EOF
seq "${FIRST:-0}" $((COUNT - 1)) | xargs -n 1 -P "${JOBS:-4}" sh "$out/one.sh" | tee "$out/said"
[ "$(grep -c ': ok' "$out/said")" = $((COUNT - ${FIRST:-0})) ]
