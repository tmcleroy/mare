#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# One game run as the launcher runs it, muted, behind the other windows, with settings and saves of its own in OUT:
#   PROGRAMS=/Applications/MARE.app/Contents/MacOS LIMIT=240 tools/try_game.sh OUT GAME [the program's own options]
# The ROM set is the one the launcher has. Its log is OUT/GAME.log; exit 142: it had not ended after LIMIT seconds.
set -u
out=$1 game=$2; shift 2
programs=${PROGRAMS:-/Applications/MARE.app/Contents/MacOS}
ini="$HOME/Library/Application Support/MARE/launcher.ini"
rom=$(awk -v s="[game.$game]" '$0==s{p=1;next} /^\[/{p=0} p&&/^rom=/{sub(/^rom=/,"");print;exit}' "$ini")
# Match the launcher, which creates the save directory before starting a game.
mkdir -p "$out/$game-saves" || exit 1
SDL_MAC_BACKGROUND_APP=1 perl -e 'alarm shift; exec @ARGV' "${LIMIT:-240}" "$programs/$game" --roms "$rom" \
    --settings "$out/$game.ini" --saves "$out/$game-saves" --mute "$@" > "$out/$game.log" 2>&1 < /dev/null
code=$?
echo "$game: exit $code"
exit $code
