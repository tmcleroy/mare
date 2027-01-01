#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# What a Mac release is linked with, made from source for the macOS the app says it needs: SDL 3 and liblzma, both static, in FOLDER (build/deps/mac).
# Homebrew's are made for the building Mac's own macOS and no older one. Made once; again when a version or the macOS changes. Some two minutes.
#   tools/release/mac_deps.sh [FOLDER]        (JOBS=n)
#   then: SDL3_DIR=FOLDER/lib/cmake/SDL3 LZMA_DIR=FOLDER for tools/make_app.sh and naomi/tools/build_programs.sh
set -eu
cd "$(dirname "$0")/../.."
OUT=${1:-build/deps/mac}
mkdir -p "$OUT/source"; OUT=$(cd "$OUT" && pwd)
MACOS=$(sed -n 's|.*<key>LSMinimumSystemVersion</key><string>\(.*\)</string>.*|\1|p' tools/release/Info.plist)
# (the versions and checksums are windows.sh's: one place says them)
pinned() { sed -n "s/^$1=//p" tools/release/windows.sh; }
SDL=$(pinned SDL_VERSION) XZ=$(pinned XZ_VERSION)
made="SDL $SDL xz $XZ macOS $MACOS"
[ "$(cat "$OUT/made.txt" 2> /dev/null)" != "$made" ] || { echo "there already: $made"; exit 0; }
fetch() { # file, URL, SHA-256
    [ -f "$OUT/source/$1" ] || { curl -fsSL -o "$OUT/source/$1.part" "$2" && mv "$OUT/source/$1.part" "$OUT/source/$1"; }
    echo "$3  $OUT/source/$1" | shasum -a 256 -c - > /dev/null || { echo "error: $1 is not the one pinned in windows.sh" >&2; exit 1; }
    tar -xzf "$OUT/source/$1" -C "$OUT/source"
}
fetch "SDL3-$SDL.tar.gz" "https://github.com/libsdl-org/SDL/releases/download/release-$SDL/SDL3-$SDL.tar.gz" "$(pinned SDL_SHA256)"
fetch "xz-$XZ.tar.gz" "https://github.com/tukaani-project/xz/releases/download/v$XZ/xz-$XZ.tar.gz" "$(pinned XZ_SHA256)"
build() { # source folder, options
    from=$1; shift
    cmake -S "$OUT/source/$from" -B "$OUT/source/$from-build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET="$MACOS" \
        -DBUILD_SHARED_LIBS=OFF -DCMAKE_INSTALL_PREFIX="$OUT" "$@" > "$OUT/source/$from.txt" 2>&1 &&
        cmake --build "$OUT/source/$from-build" -j"${JOBS:-4}" --target install >> "$OUT/source/$from.txt" 2>&1 || { tail -30 "$OUT/source/$from.txt"; exit 1; }
    rm -rf "$OUT/source/$from-build"
}
build "SDL3-$SDL" -DSDL_SHARED=OFF -DSDL_STATIC=ON -DSDL_TEST_LIBRARY=OFF
build "xz-$XZ" -DXZ_TOOL_XZ=OFF -DXZ_TOOL_XZDEC=OFF -DXZ_TOOL_LZMADEC=OFF -DXZ_TOOL_LZMAINFO=OFF -DXZ_TOOL_SCRIPTS=OFF -DXZ_DOC=OFF -DXZ_NLS=OFF
echo "$made" > "$OUT/made.txt"
echo "made $OUT: $made"
