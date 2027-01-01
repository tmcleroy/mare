#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of naomicomp; after cps2recomp's.
#
# The collection: one launcher for every game (recomp-common's launcher with LAUNCHER_COLLECTION; launcher/src/
# description.cpp), in build/collection/ with each game's program beside it. The games are built together in
# build/games/ (the shared code compiled once for all of them), each program put in build/<id>/, with its translations
# (work/<id>/gen, from tools/translate.sh; a game with none is built without, and runs interpreted).
# Run from the repository's top.
#   B=folder   where (build/collection)
#   GAMES="a b" those games only (a test; the app has them all)
set -eu
B=${B:-build/collection}
GAMES=${GAMES:-$(for cfg in games/*/game.cfg; do printf '%s ' "$(basename "$(dirname "$cfg")")"; done)}
mkdir -p "$B"
cmake -S . -B build/games -G Ninja -DGAMES="$GAMES" -DGAMES_OUT="$PWD/build" -DCMAKE_BUILD_TYPE=Release ${CCACHE_ARGS:-} > /dev/null
ninja -C build/games $GAMES > /dev/null
for id in $GAMES; do
    cp -p "build/$id/$id" "$B/"
    echo "$id: build/$id/$id"
done
cmake -S . -B "$B/build" -G Ninja -DGAME="$(basename "$(dirname "$(ls games/*/game.cfg | head -1)")")" -DCOLLECTION=ON \
    -DCMAKE_BUILD_TYPE=Release ${CCACHE_ARGS:-} > /dev/null
ninja -C "$B/build" naomicomp-launcher > /dev/null
cp -p "$B/build/naomicomp-launcher" "$B/"
# (the scene viewer, opened by the launcher's Tools and the in-game menu: cps2recomp's tools/diorama)
cp tools/diorama/diorama.html "$B/"
echo "built $B/naomicomp-launcher"
