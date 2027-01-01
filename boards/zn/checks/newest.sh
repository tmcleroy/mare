#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# Newest controls (Board::controlsLate) only hands the game each reading of the controls sooner: the same play with it off, and with it on
# and every press that many frames later, is the same game. Tekken's program takes a few clocks more or less by what is pressed, and a
# counter of its own then goes another way in time: there (BRIEF=1) many short moments of one play are compared instead.
#   [BRIEF=1] boards/zn/checks/newest.sh BUILD_FOLDER GAME ROMS [FRAMES]
set -eu
build=$1 game=$2 roms=$3 frames=${4:-6000}
MARE_CLOCK=1798000000; export MARE_CLOCK
wait=$(sed -n 's/.*game\.controlsWait = \([0-9]\).*/\1/p' "games/$game/src/"* | head -1)
[ "$game" != tektagt ] || wait=1 # (Tekken 3's source)
how="--win 0"; [ -z "${BRIEF:-}" ] || how="--win 3 --brief 1"
# shellcheck disable=SC2086
out=$("$build/checks/$game-lag" "$roms" --blind 900 $how --frames "$frames" --shift "$wait") && right=ok || right=FAIL
echo "$right $game: $(printf '%s\n' "$out" | tail -1 | cut -c1-260)"
[ "$right" = ok ]
