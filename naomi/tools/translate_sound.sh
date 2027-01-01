#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# Translates the game's sound driver, the ARM7 program it uploads to sound RAM (docs/SOUND.md section 8): the game runs
# until it lets the ARM go with the driver game.cfg names (sound_driver), and what is in sound RAM then becomes C++ in
# work/<id>/sound. A driver the C++ driver runs in place of (sound_driver = c++ HASH) too: what it hands back to the ARM
# then runs translated.
#   tools/translate_sound.sh ID ROMS [RUNNER]   (RUNNER: a naomi-headless of any game; build/<id>'s by default)
set -eu
cd "$(dirname "$0")/.."
id=$1 ROMS=$2 RUNNER=${3:-${B:-build/$1}/naomi-headless}
stops=""
driver=$(sed -n 's/^sound_driver = //p' "games/$id/game.cfg")
case $driver in
"") echo "translate_sound: games/$id/game.cfg does not name its sound_driver" >&2; exit 1 ;;
"c++ "*) driver=${driver#c++ }; stops=--stops ;;
c++) echo "translate_sound: games/$id/game.cfg: sound_driver = c++ and the driver's hash (docs/SOUND.md section 8)" >&2; exit 1 ;;
esac
mkdir -p "work/$id/sound"
"$RUNNER" --game "games/$id/game.cfg" --roms "$ROMS" --frames 3000 --no-draw --sound-program "work/$id/$driver.bin" > "work/$id/sound-program.log" 2>&1 ||
    { tail -2 "work/$id/sound-program.log" >&2; exit 1; }
# (code the driver was seen to run that following it does not find: none is known to be needed)
seeds=""; [ ! -f "games/$id/sound_seeds.txt" ] || seeds="--seeds games/$id/sound_seeds.txt"
# shellcheck disable=SC2086
echo "$id: $(python3 tools/translate_arm.py "work/$id/sound" "work/$id/$driver.bin" $stops $seeds)"
