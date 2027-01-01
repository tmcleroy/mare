#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# The NAOMI and Atomiswave games' programs, from translations already made (naomi/work/<id>, translate_all.sh's): no ROM set needed.
#   tools/build_programs.sh [GAMES...]   (JOBS=n; OUT=build/programs)
# On a Mac, for a build to give out: SDL3_DIR and LZMA_DIR from ../tools/release/mac_deps.sh, and RELEASE=1, which refuses what is linked from
# anything made for a newer macOS than the app says.
# Every game at once, so no processor waits for one game's last file; ccache is used where there is one. A game that isn't translated is
# not built, one that doesn't build is named, and either ends this with an error once the others are done.
set -eu
cd "$(dirname "$0")/.."
OUT=${OUT:-build/programs}
[ $# -gt 0 ] || set -- $(for cfg in games/*/game.cfg; do basename "$(dirname "$cfg")"; done)
mkdir -p build "$OUT"
good="" bad=""
for id in "$@"; do
    if [ -f "work/$id/translated" ]; then good="$good $id"; else echo "NOT TRANSLATED $id" >&2; bad="$bad $id"; fi
done
[ -n "$good" ] || { echo "none translated"; exit 1; }
lzma=""; [ -z "${LZMA_DIR:-}" ] || lzma="-DLZMA_INCLUDE=$LZMA_DIR/include -DLZMA_LIBRARY=$LZMA_DIR/lib/liblzma.a"
cache=""; ! command -v ccache > /dev/null || cache="-DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache"
# shellcheck disable=SC2086
cmake -S . -B build/games -G Ninja $cache $lzma ${SDL3_DIR:+-DSDL3_DIR="$SDL3_DIR"} -DGAME="${good##* }" -DGAMES="$good" -DGAMES_OUT="$PWD/build/out" -DREQUIRE_NATIVE=ON -DCMAKE_BUILD_TYPE=Release > build/configure.txt 2>&1 ||
    { tail -30 build/configure.txt; exit 1; }
for id in "$@"; do rm -f "$OUT/$id.native"; done
# (-k 0: one that fails doesn't stop the others. Then each is asked for by itself: nothing to do, or it is one that failed)
# shellcheck disable=SC2086
ninja -C build/games ${JOBS:+-j$JOBS} -k 0 $good > build/games.txt 2>&1 || true
for id in $good; do
    if ninja -C build/games ${JOBS:+-j$JOBS} "$id" > "build/$id.txt" 2>&1; then
        cp -p "build/out/$id/$id" "$OUT/"
        # (what the launcher knows a native game by: launcher/catalog.py)
        echo "program and sound driver translated" > "$OUT/$id.native"
    else
        echo "NOT BUILT $id"; tail -5 "build/$id.txt"; bad="$bad $id"
    fi
done
# shellcheck disable=SC2086
[ -z "${RELEASE:-}" ] || [ "$(uname)" != Darwin ] || ../tools/release/check_macos.sh build/games $good
# shellcheck disable=SC2086
[ "$(uname)" != Darwin ] || [ -n "$bad" ] || python3 ../tools/online_build.py $good --check build/games > build/online-build.txt
echo "$(ls "$OUT"/*.native | wc -l | tr -d ' ') programs"
[ -z "$bad" ] || { echo "error: no program for:$bad" >&2; exit 1; }
