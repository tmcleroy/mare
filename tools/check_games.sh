#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# State, rollback and online checks (boards/zn/checks) of several games, a few at a time, each game's result on a line.
#   tools/check_games.sh BUILD_FOLDER ROMS GAME...      (JOBS=3)
set -eu
if [ "$1" = --one ]; then
    build=$2 roms=$3 game=$4 out="" bad=0
    PORT=$((20000 + $$ % 20000)); export PORT # (several at once: a port each)
    for c in state rollback online; do
        [ $c = online ] && grep -q '^players = 1$' "games/$game/game.cfg" && continue
        if said=$("boards/zn/checks/$c.sh" "$build" "$game" "$roms" 2>&1); then out="$out $c ok"; else out="$out $c FAILED ($(echo "$said" | tail -2 | tr '\n' ' '))"; bad=1; fi
    done
    echo "$game:$out"
    exit $bad
fi
build=$1 roms=$2; shift 2
printf '%s\n' "$@" | xargs -n 1 -P "${JOBS:-3}" "$0" --one "$build" "$roms"
