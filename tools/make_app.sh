#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# The Mac app, for this Mac (Apple silicon), to try the games in: build/app/MARE.app, the launcher with every game's program
# beside it. Not a release: no Intel code, no archive (tools/release/macos.sh makes those from it).
#   SDL3_DIR=<a static SDL 3's lib/cmake/SDL3> [LIBRASHADER=<librashader.dylib>]
#       [SHADERS=<its shader presets>] [JOBS=n] tools/make_app.sh   (GAMES="a b", NAOMI_GAMES="c d" or none: those alone, for a test)
# RELEASE=1 (tools/release/release.sh): stops where an app to give out would lack something (a game, the shaders).
# Every game must be translated, and everything run on the macOS the app says (ALLOW_INTERPRETED=1, ALLOW_NEWER_MACOS=1: a build to
# try things in on this Mac, not one to give out).
# The NAOMI and Atomiswave games' programs are taken from naomi/build/programs (naomi/tools/translate_all.sh makes them,
# on whichever machine); a game with no program there is left out, and said.
set -eu
cd "$(dirname "$0")/.."
: "${SDL3_DIR:?a static SDL 3 (its lib/cmake/SDL3 folder)}"
NAME=MARE
VERSION=${VERSION:-$(cat VERSION)}
BUILD=build/app-build
APP=build/app/$NAME.app
ids() { for cfg in "$1"/*/game.cfg; do basename "$(dirname "$cfg")"; done; }
GAMES=${GAMES:-$(ids games)}
NAOMI_GAMES=${NAOMI_GAMES:-$(ids naomi/games)}
[ "$NAOMI_GAMES" != none ] || NAOMI_GAMES=""
if [ -n "${RELEASE:-}" ]; then # (said before anything is built)
    [ -z "${ALLOW_INTERPRETED:-}${ALLOW_NEWER_MACOS:-}" ] || { echo "error: a release has no interpreted games, and runs on the macOS it says" >&2; exit 1; }
    [ -f "${LIBRASHADER:-}" ] && [ -d "${SHADERS:-}" ] || { echo "error: a release needs LIBRASHADER and SHADERS" >&2; exit 1; }
    for id in $NAOMI_GAMES; do
        [ -x "naomi/build/programs/$id" ] && [ -f "naomi/build/programs/$id.native" ] || { echo "error: no translated program for $id in naomi/build/programs: naomi/tools/build_programs.sh" >&2; exit 1; }
    done
fi
# LZMA_DIR (tools/release/mac_deps.sh's folder): liblzma made for the macOS the app says, in place of Homebrew's
LZMA=""; [ -z "${LZMA_DIR:-}" ] || LZMA="-DLZMA_INCLUDE=$LZMA_DIR/include -DLZMA_LIBRARY=$LZMA_DIR/lib/liblzma.a"
CC=""; command -v ccache > /dev/null && CC="-DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache"
# shellcheck disable=SC2086
cmake -S . -B "$BUILD" -G Ninja $CC $LZMA -DCMAKE_BUILD_TYPE=Release -DLAUNCHER=ON -DGAMES="$(echo $GAMES | tr ' ' ';')" -DREQUIRE_NATIVE="$([ -n "${ALLOW_INTERPRETED:-}" ] && echo OFF || echo ON)" -DSDL3_DIR="$SDL3_DIR" \
    -DMARE_VERSION="$VERSION" -DMARE_UPDATE_REPO="${UPDATE_REPO:-tmcleroy/mare}" \
    -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=13.0 > /dev/null
# (what goes into the app alone, not the headless runners)
python3 tools/check_records.py "$BUILD" || true # (what it removes is made here)
# shellcheck disable=SC2086
cmake --build "$BUILD" -j"${JOBS:-3}" --target launcher $GAMES
# (online play goes by what each program is made of: nothing in it may be left out of its number)
# shellcheck disable=SC2086
[ -z "$GAMES" ] || python3 tools/online_build.py $GAMES --check "$BUILD" > "$BUILD/online-build.txt"
rm -rf "$APP"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources" "$APP/Contents/Frameworks"
cp "$BUILD/mare-launcher" "$APP/Contents/MacOS/"
for id in $GAMES; do
    cp "$BUILD/$id" "$APP/Contents/MacOS/"
done
for id in $NAOMI_GAMES; do
    if [ -x "naomi/build/programs/$id" ]; then
        # (translate_all.sh writes the .native; without it the launcher would mark the game "Not native yet", and it may be)
        [ -f "naomi/build/programs/$id.native" ] || [ -n "${ALLOW_INTERPRETED:-}" ] || { echo "error: $id has no naomi/build/programs/$id.native: not known to be translated" >&2; exit 1; }
        cp "naomi/build/programs/$id" "$APP/Contents/MacOS/"
    else
        echo "left out: $id has no program in naomi/build/programs" >&2
    fi
done
strip -x "$APP/Contents/MacOS/"* 2> /dev/null
# What the NAOMI programs take from Homebrew, carried in the app
for exe in "$APP/Contents/MacOS/"*; do
    otool -L "$exe" | awk '/opt\/homebrew|usr\/local/ {print $1}' | while read -r lib; do
        base=$(basename "$lib")
        if [ ! -f "$APP/Contents/Frameworks/$base" ]; then
            cp -L "$lib" "$APP/Contents/Frameworks/$base"
            chmod u+w "$APP/Contents/Frameworks/$base"
            install_name_tool -id "@executable_path/../Frameworks/$base" "$APP/Contents/Frameworks/$base" 2> /dev/null
        fi
        install_name_tool -change "$lib" "@executable_path/../Frameworks/$base" "$exe" 2> /dev/null
    done
done
sed -e "s/@VERSION@/$VERSION/g; s/@NAME@/$NAME/g; s/@APP_ID@/io.github.tmcleroy.mare/g; s/@EXE@/mare-launcher/g" \
    tools/release/Info.plist > "$APP/Contents/Info.plist"
echo "$VERSION" > "$APP/Contents/Resources/version.txt" # (the games read it: frontend/app_version.h)
tools/release/build_id.sh "$APP/Contents/MacOS" > "$APP/Contents/Resources/build.txt" # (frontend/player_backup.h)
cp LICENSE THIRD_PARTY_NOTICES.md assets/icon/icon.icns "$APP/Contents/Resources/"
cp naomi/tools/diorama/diorama.html "$APP/Contents/Resources/" # (the launcher's Tools: Scene diorama; without it no saved scene is listed)
cp naomi/THIRD_PARTY_NOTICES.md "$APP/Contents/Resources/THIRD_PARTY_NOTICES-naomi.md"
cp -R licenses "$APP/Contents/Resources/licenses"
[ -z "${LIBRASHADER:-}" ] || cp "$LIBRASHADER" "$APP/Contents/Frameworks/"
[ -z "${SHADERS:-}" ] || { tools/check_shaders.sh "$SHADERS" && cp -R "$SHADERS" "$APP/Contents/Resources/shaders"; }
# (all of it runs on the macOS the app says it needs: a program or library made for a newer one than that doesn't start there)
needs=$(sed -n 's|.*<key>LSMinimumSystemVersion</key><string>\(.*\)</string>.*|\1|p' "$APP/Contents/Info.plist")
newer=""
for binary in "$APP/Contents/MacOS/"* "$APP/Contents/Frameworks/"*; do
    [ -f "$binary" ] || continue
    has=$(vtool -show-build "$binary" | awk '$1 == "minos" {print $2; exit}')
    [ "$(printf '%s\n%s\n' "$has" "$needs" | sort -V | tail -1)" = "$needs" ] || newer="$newer $(basename "$binary")($has)"
done
# (and what they are linked from, which a finished program doesn't say; the NAOMI programs' own: naomi/tools/build_programs.sh)
# shellcheck disable=SC2086
tools/release/check_macos.sh "$BUILD" launcher $GAMES || newer="$newer what-they-are-linked-from"
if [ -n "$newer" ]; then
    echo "these need a newer macOS than the $needs the app says:$newer" >&2
    [ -n "${ALLOW_NEWER_MACOS:-}" ] || { echo "error: build them for $needs (tools/release/mac_deps.sh makes the SDL3_DIR and LZMA_DIR for it, for naomi/tools/build_programs.sh too), or ALLOW_NEWER_MACOS=1 for this Mac alone" >&2; exit 1; }
fi
codesign --force --deep -s - "$APP"
for binary in "$APP/Contents/MacOS/"*; do
    if otool -L "$binary" | grep '/opt/homebrew\|/usr/local'; then
        echo "error: $binary needs a library outside macOS" >&2
        exit 1
    fi
done
codesign -v "$APP"
echo "made $APP"
