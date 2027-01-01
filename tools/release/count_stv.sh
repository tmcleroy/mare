#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# What runs how often in the ST-V games' play, for tools/release/linux.sh to compile them from: each game is built to count, played by
# made-up hands without a window for 100 seconds, and the counts put together in work/stv-counts-<system>.profdata. Some 45 minutes. Again whenever
# the board, the SH-2 or its translator has changed: counts of changed code are left out by the compiler, no worse than none.
# Run in the image linux.sh is run in, with the same clang.
#   SDL3_DIR=<a static SDL 3's lib/cmake/SDL3> [JOBS=n] [GAMES="a b"] tools/release/count_stv.sh ROMS
set -eu
cd "$(dirname "$0")/../.."
roms=${1:?usage: tools/release/count_stv.sh ROMS}
: "${SDL3_DIR:?a static SDL 3 (its lib/cmake/SDL3 folder)}"
case "$(uname -m)" in aarch64 | arm64) system=linux-arm64 ;; *) system=linux-$(uname -m) ;; esac
GAMES=${GAMES:-$(grep -l '^board *= *stv' games/*/game.cfg | while read -r cfg; do basename "$(dirname "$cfg")"; done | tr '\n' ' ')}
build=build/count_stv
counts=$PWD/$build/counts
rm -rf "$counts"; mkdir -p "$counts"
flags="-fprofile-generate=$counts/other -fprofile-update=atomic" # (atomic: the VDPs' thread counts too)
cmake -S . -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DLAUNCHER=OFF -DREQUIRE_NATIVE=ON -DGAMES="$(echo $GAMES | tr ' ' ';')" -DSDL3_DIR="$SDL3_DIR" \
    -DCMAKE_C_COMPILER="${CC:-clang}" -DCMAKE_CXX_COMPILER="${CXX:-clang++}" -DNATIVE_OPTIMIZE=-O2 -DCMAKE_C_FLAGS="$flags" -DCMAKE_CXX_FLAGS="$flags" > /dev/null
ninja -C "$build" -j"${JOBS:-4}" $(for id in $GAMES; do echo "$id-headless"; done)
export MARE_CLOCK=1798000000
printf '%s\n' $GAMES | xargs -P 4 -I{} sh -ec '
    coin=$(sed -n "s/^check_coin = //p" "games/$1/game.cfg")
    LLVM_PROFILE_FILE=$2/counts/$1.profraw "$2/checks/$1-headless" --game "games/$1/game.cfg" --roms "$3" --frames 6000 --play "7:${coin:-900}" > "$2/counts/$1.log" 2>&1 ||
        { echo "$1 did not run through: $2/counts/$1.log" >&2; exit 1; }
    echo "counted $1"' sh {} "$build" "$roms"
"${PROFDATA:-llvm-profdata}" merge -o "work/stv-counts-$system.profdata.new" "$counts"/*.profraw
mv "work/stv-counts-$system.profdata.new" "work/stv-counts-$system.profdata"
echo "work/stv-counts-$system.profdata: $(echo $GAMES | wc -w | tr -d ' ') games"
