#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# Every game's code translated from the player's sets by the committed block lists, then every game's program built.
#   tools/translate_all.sh ROMS [GAMES...]   (JOBS=n; OUT=build/programs)
# On a Mac, for programs that run on other Macs too, SDL3_DIR=<a static SDL 3's lib/cmake/SDL3>, the one tools/make_app.sh is given:
# Homebrew's SDL is for the building Mac's own macOS and no older one.
# One headless runner reads every game's code (--game says which), so the board is compiled once.
set -eu
cd "$(dirname "$0")/.."
ROMS=${1:?usage: tools/translate_all.sh ROMS [GAMES...]}; shift
OUT=${OUT:-build/programs}
[ $# -gt 0 ] || set -- $(for cfg in games/*/game.cfg; do basename "$(dirname "$cfg")"; done)
cmake -S . -B build/runner -G Ninja -DGAME=mvsc2 -DWORK_DIR="$PWD/build/none" -DCMAKE_BUILD_TYPE=Release > /dev/null
ninja -C build/runner ${JOBS:+-j$JOBS} naomi-headless > build/runner.txt || { tail -30 build/runner.txt; exit 1; }
# (one game's: the reader's 3 is a few blocks not found, left to the interpreter, as in translate.sh)
cat > build/translate_one.sh <<'ONE'
id=$1; log="work/$id/block-code.txt"
mkdir -p "work/$id"; rm -f "work/$id/translated"
status=0
build/runner/naomi-headless --game "games/$id/game.cfg" --roms "$2" --block-code "games/$id/block_list" "work/$id/blocks.txt" > "$log" 2>&1 || status=$?
if { [ $status = 0 ] || [ $status = 3 ]; } && python3 tools/translate.py "work/$id/gen" "work/$id/blocks.txt" >> "$log" 2>&1; then
    if sound=$(tools/translate_sound.sh "$id" "$2" build/runner/naomi-headless 2>&1); then
        touch "work/$id/translated"; echo "$sound"
    else
        echo "NOT TRANSLATED $id: $(echo "$sound" | tail -1)"; exit 0
    fi
    echo "translated $id: $(grep -E '^block code: [0-9]+ of' "$log" | head -1)"
else
    echo "NOT TRANSLATED $id ($status): $(tail -2 "$log" | tr '\n' ' ')"
fi
ONE
printf '%s\n' "$@" | xargs -P "${TRANSLATE_JOBS:-4}" -I{} sh build/translate_one.sh {} "$ROMS"
# (a game that was not translated is not built: it would run interpreted. This ends with an error if any has no program)
OUT="$OUT" tools/build_programs.sh "$@"
