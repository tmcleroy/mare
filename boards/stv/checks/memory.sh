#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# The ST-V games' translated programs built to stop at a wrong access to memory (MEMORY_CHECK: the address sanitizer, and an index
# looked at in every vector and array), through the state and rollback checks and a long play. The lookups of translated code count
# frames as they go, and note where there is none: here they begin at a million, and a part of the code is left to the interpreter (the
# shares printed are those of this build alone). Slow, and each game's build is deleted when it has passed.
#   boards/stv/checks/memory.sh BUILD_FOLDER ROMS [GAME...]     FRAMES=20000: the play's   JOBS=4   KEEP=1: the builds stay
set -eu
build=$1 roms=$2; shift 2
[ $# -gt 0 ] || set -- $(grep -l '^board = stv' games/*/game.cfg | sed 's,games/\(.*\)/game.cfg,\1,')
# (no names of functions in what it reports: atos, which looks them up on a Mac, may wait for ever)
ASAN_OPTIONS=${ASAN_OPTIONS:-detect_leaks=0:symbolize=0}; export ASAN_OPTIONS
MARE_CLOCK=1798000000; export MARE_CLOCK
if [ -f "$build/CMakeCache.txt" ]; then
    cmake "$build" > /dev/null # (every time: a tree copied here may have a CMakeLists.txt that is new and yet older than the build)
else
    cmake -S . -B "$build" -DMEMORY_CHECK=ON ${CMAKE_FLAGS:-} > /dev/null
fi
grep -q '^MEMORY_CHECK:BOOL=ON' "$build/CMakeCache.txt" || { echo "memory: $build is not a build with MEMORY_CHECK"; exit 2; }
log=$(mktemp); trap 'rm -f "$log"' EXIT
bad=0
step() { # NAME COMMAND...
    name=$1; shift
    if "$@" > "$log" 2>&1; then
        echo "memory $game, $name: nothing wrong; $(tail -1 "$log")"
    else
        echo "memory $game, $name: FAILED"; grep -m 12 -E 'ERROR|assertion|^ *#[0-9]' "$log" || tail -5 "$log"; bad=1
    fi
}
cmake --build "$build" -j"${JOBS:-4}" --target mare-sound-code-check > "$log" 2>&1 || { tail -5 "$log"; exit 1; }
"$build/mare-sound-code-check" || { echo "memory: the lookup of sound code FAILED"; bad=1; }
for game; do
    [ -d "work/$game/native" ] || { echo "memory $game: not translated"; bad=1; continue; }
    cmake "$build" > /dev/null # (a game translated since the last time has its programs only from here on)
    cmake --build "$build" -j"${JOBS:-4}" --target "$game" "$game-headless" > "$log" 2>&1 || { grep -m 5 error: "$log" || tail -5 "$log"; echo "memory $game: NOT BUILT"; bad=1; continue; }
    # (some sanitizers hang as the program starts, before main: Apple clang 17's on macOS 26 does)
    perl -e 'alarm 120; exec @ARGV' "$build/checks/$game-headless" --game "games/$game/game.cfg" --roms "$roms" --frames 1 > "$log" 2>&1 || {
        echo "memory $game: does not start, NOTHING CHECKED"; tail -3 "$log"; bad=1; continue; }
    was=$bad bad=0
    step state boards/zn/checks/state.sh "$build" "$game" "$roms"
    step rollback boards/zn/checks/rollback.sh "$build" "$game" "$roms"
    step "a play" "$build/checks/$game-headless" --game "games/$game/game.cfg" --roms "$roms" --frames "${FRAMES:-20000}" --play 5:1400
    [ -n "${KEEP:-}" ] || [ $bad = 1 ] || { rm -rf "$build/CMakeFiles/$game"-native.dir "$build/CMakeFiles/$game"*.dir/*.o; rm -rf "$build/$game" "$build/checks/$game-headless"; }
    [ $was = 0 ] || bad=1
done
exit $bad
