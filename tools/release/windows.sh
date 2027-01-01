#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE; after spelunkomp's.
# The Windows build (x86_64, Windows 10 on), cross-compiled on Linux: build/windows/MARE-windows-x64.zip, a folder MARE/ with
# the launcher, every game's program, SDL3.dll and the shaders, and update-windows-x64.txt, what a launcher updates itself from
# (docs/UPDATES.md; the name is the one recomp-common's update.cpp looks for). A release: VERSION=... and UPDATE_REPO
# (tmcleroy/mare), the repository it will be in. Run on Linux with the packages of spelunkomp's tools/release/Dockerfile.
#   [GAMES="a b"] [NAOMI_GAMES="c d"] [JOBS=n] [ALLOW_INTERPRETED=1] tools/release/windows.sh
# GAMES, NAOMI_GAMES: those alone, for a test ("none": none of them). Needed before: the games' translated code, work/<id>/
# and naomi/work/<id>/ (made from the player's sets, on any machine: never in the repository). ALLOW_INTERPRETED=1: a build for
# trying the games in, those not translated yet included; the launcher marks them.
# The compiler is llvm-mingw's clang, for UCRT. MARE/ holds only what is made here: unpack it over an install, so its rom/ stays.
set -eu
cd "$(dirname "$0")/../.."
ROOT=$PWD
SYSTEM=windows-x64
VERSION=${VERSION:-$(cat VERSION)}
JOBS=${JOBS:-4}
DEPS=$ROOT/build/deps
BUILD=$ROOT/build/windows/$SYSTEM
STAGE=$ROOT/build/windows/stage/MARE
NATIVE=$([ -n "${ALLOW_INTERPRETED:-}" ] && echo OFF || echo ON)
fail() { echo "error: $*" >&2; exit 1; }
ids() { for cfg in "$1"/*/game.cfg; do basename "$(dirname "$cfg")"; done; }
GAMES=${GAMES:-$(ids games)}
NAOMI_GAMES=${NAOMI_GAMES:-$(ids naomi/games)}
[ "$GAMES" != none ] || GAMES=""
[ "$NAOMI_GAMES" != none ] || NAOMI_GAMES=""
[ -n "$GAMES" ] || fail "GAMES: one at least (the launcher is built beside it)"
mkdir -p "$DEPS" "$BUILD"

# --- What it is built with, each archive checked against its SHA-256 ---
LLVM_MINGW_VERSION=20261104
SDL_VERSION=3.4.16
SDL_SHA256=7322236cd12090c3eb40b9728be4d49c76f66ad17d04369584d4ecad5cf77c68
XZ_VERSION=5.8.1
XZ_SHA256=507825b599356c10dca1cd720c9d0d0c9d5400b9de300af00e4d1ea150795543
fetch() { # file, URL, SHA-256
    [ -f "$DEPS/$1" ] || { curl -fsSL -o "$DEPS/$1.part" "$2" && mv "$DEPS/$1.part" "$DEPS/$1"; }
    echo "$3  $DEPS/$1" | sha256sum -c - > /dev/null || fail "$1 is not the one pinned here"
}
case "$(uname -m)" in
    x86_64) host=x86_64; llvm_sha256=919380403de87dca3c581c2053230cd298af5e891286628ba0613b7fed370926 ;;
    aarch64 | arm64) host=aarch64; llvm_sha256=595e95bdffabfc62559fe26e30bdfbccf277cbaed4902793555015ee47306b94 ;;
    *) fail "no llvm-mingw for a $(uname -m) host" ;;
esac
llvm=llvm-mingw-$LLVM_MINGW_VERSION-ucrt-ubuntu-22.04-$host
export LLVM_MINGW="$DEPS/$llvm"
if [ ! -x "$LLVM_MINGW/bin/x86_64-w64-mingw32-clang" ]; then
    fetch "$llvm.tar.xz" "https://github.com/mstorsjo/llvm-mingw/releases/download/$LLVM_MINGW_VERSION/$llvm.tar.xz" $llvm_sha256
    tar -xf "$DEPS/$llvm.tar.xz" -C "$DEPS"
fi
TOOLCHAIN=$ROOT/tools/release/mingw-w64-clang.cmake
python3 tools/gen_shaders_d3d.py check # (a shader changed and not made again for Direct3D 12 would be the old one here only)
# (SDL from its source, with a change for old drivers' Direct3D 12: patch_sdl.py; built again when that changes)
SDL_SOURCE=$DEPS/SDL3-$SDL_VERSION
SDL=$DEPS/sdl-$SYSTEM
patch=$(cat tools/release/patch_sdl.py tools/release/sdl/D3D12_Blit.h | sha256sum | cut -d' ' -f1)
if [ ! -f "$SDL/bin/SDL3.dll" ] || [ "$(cat "$SDL/patch.txt" 2> /dev/null)" != "$SDL_VERSION $patch" ]; then
    fetch "SDL3-$SDL_VERSION.tar.gz" "https://github.com/libsdl-org/SDL/releases/download/release-$SDL_VERSION/SDL3-$SDL_VERSION.tar.gz" $SDL_SHA256
    rm -rf "$SDL_SOURCE" "$SDL"
    tar -xzf "$DEPS/SDL3-$SDL_VERSION.tar.gz" -C "$DEPS"
    python3 tools/release/patch_sdl.py "$SDL_SOURCE"
    cmake -S "$SDL_SOURCE" -B "$DEPS/sdl-$SYSTEM-build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE="$TOOLCHAIN" -DSDL_SHARED=ON \
        -DSDL_STATIC=OFF -DSDL_TEST_LIBRARY=OFF -DCMAKE_SHARED_LINKER_FLAGS=-static -DCMAKE_INSTALL_PREFIX="$SDL" > "$DEPS/sdl-configure.txt"
    cmake --build "$DEPS/sdl-$SYSTEM-build" -j"$JOBS" --target install > "$DEPS/sdl-build.txt" || { tail -30 "$DEPS/sdl-build.txt"; exit 1; }
    "$LLVM_MINGW/bin/x86_64-w64-mingw32-strip" "$SDL/bin/SDL3.dll"
    echo "$SDL_VERSION $patch" > "$SDL/patch.txt"
fi
XZ=$DEPS/xz-mingw
if [ ! -f "$XZ/lib/liblzma.a" ]; then
    fetch "xz-$XZ_VERSION.tar.gz" "https://github.com/tukaani-project/xz/releases/download/v$XZ_VERSION/xz-$XZ_VERSION.tar.gz" $XZ_SHA256
    tar -xzf "$DEPS/xz-$XZ_VERSION.tar.gz" -C "$DEPS"
    cmake -S "$DEPS/xz-$XZ_VERSION" -B "$DEPS/xz-mingw-build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE="$TOOLCHAIN" \
        -DBUILD_SHARED_LIBS=OFF -DXZ_TOOL_XZ=OFF -DXZ_TOOL_XZDEC=OFF -DXZ_TOOL_LZMADEC=OFF -DXZ_TOOL_LZMAINFO=OFF -DXZ_TOOL_SCRIPTS=OFF \
        -DXZ_DOC=OFF -DXZ_NLS=OFF -DCMAKE_INSTALL_PREFIX="$XZ" > /dev/null
    cmake --build "$DEPS/xz-mingw-build" --target install > /dev/null
fi
# (zlib: Ubuntu's MinGW-w64 build, its headers and library alone, so that the C runtime's headers are the toolchain's)
ZLIB=$DEPS/zlib-mingw
mkdir -p "$ZLIB/include" "$ZLIB/lib"
cp -p /usr/x86_64-w64-mingw32/include/zlib.h /usr/x86_64-w64-mingw32/include/zconf.h "$ZLIB/include/"
cp -p /usr/x86_64-w64-mingw32/lib/libz.a "$ZLIB/lib/"

configure() { # source, build, options
    from=$1 to=$2; shift 2
    if command -v ccache > /dev/null; then set -- "$@" -DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache; fi
    cmake -S "$from" -B "$to" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE="$TOOLCHAIN" \
        -DSDL3_DIR="$SDL/lib/cmake/SDL3" -DZLIB_INCLUDE_DIR="$ZLIB/include" -DZLIB_LIBRARY="$ZLIB/lib/libz.a" \
        -DLZMA_INCLUDE="$XZ/include" -DLZMA_LIBRARY="$XZ/lib/liblzma.a" -DCMAKE_C_FLAGS=-DLZMA_API_STATIC -DCMAKE_CXX_FLAGS=-DLZMA_API_STATIC \
        -DCMAKE_EXE_LINKER_FLAGS=-static -DREQUIRE_NATIVE="$NATIVE" "$@" > /dev/null
}

# --- The programs: NAOMI's first, as the launcher says which of them are native (launcher/catalog.py) ---
mkdir -p naomi/build/programs
rm -f naomi/build/programs/*.native
if [ -n "$NAOMI_GAMES" ]; then
    # shellcheck disable=SC2086
    set -- $NAOMI_GAMES
    configure naomi "$BUILD-naomi" -DGAME="$1" -DGAMES="$*" -DGAMES_OUT="$BUILD-naomi/out"
    python3 tools/check_records.py "$BUILD-naomi" || true # (what it removes is made here)
    # shellcheck disable=SC2086
    ninja -C "$BUILD-naomi" -j"$JOBS" $NAOMI_GAMES
    for id in $NAOMI_GAMES; do
        ls "naomi/work/$id/gen/"*.cpp > /dev/null 2>&1 || continue
        { ls "naomi/work/$id/sound/"*.cpp > /dev/null 2>&1 || grep -q '^sound_driver = c++$' "naomi/games/$id/game.cfg"; } || continue
        echo "program and sound driver translated" > "naomi/build/programs/$id.native"
    done
fi
# shellcheck disable=SC2086
configure . "$BUILD" -DLAUNCHER=ON -DGAMES="$(echo $GAMES | tr ' ' ';')" -DMARE_VERSION="$VERSION" -DMARE_UPDATE_REPO="${UPDATE_REPO:-tmcleroy/mare}"
# (what the launcher will say of each game made here: "Not native yet" is for one that is not, nothing else)
marked=$(for id in $GAMES $NAOMI_GAMES; do grep "^{\"$id\"," "$BUILD/generated/launcher/front_games.inc" | grep -q 'true},$' || printf '%s ' "$id"; done)
if [ -n "$marked" ]; then
    [ "$NATIVE" = OFF ] || fail "the launcher would mark these \"Not native yet\": $marked"
    echo "The launcher marks these \"Not native yet\": $marked"
fi
# shellcheck disable=SC2086
python3 tools/check_records.py "$BUILD" || true # (what it removes is made here)
ninja -C "$BUILD" -j"$JOBS" launcher $GAMES

# --- The folder ---
rm -rf "$ROOT/build/windows/stage"
mkdir -p "$STAGE/licenses"
cp "$BUILD/mare-launcher.exe" "$STAGE/"
for id in $GAMES; do cp "$BUILD/$id.exe" "$STAGE/"; done
for id in $NAOMI_GAMES; do cp "$BUILD-naomi/out/$id/$id.exe" "$STAGE/"; done
cp "$SDL/bin/SDL3.dll" "$STAGE/"
# (the programs with their symbols, kept here and not in the archive: a crash log's program+offset into a function's name)
rm -rf "$ROOT/build/windows/symbols" && mkdir -p "$ROOT/build/windows/symbols" && cp "$STAGE"/*.exe "$ROOT/build/windows/symbols/"
"$LLVM_MINGW/bin/x86_64-w64-mingw32-strip" "$STAGE"/*.exe
LIBRA=$(naomi/tools/librashader.sh --windows)
cp "$LIBRA/librashader.dll" "$STAGE/"
tools/check_shaders.sh "$LIBRA/shaders"
cp -R "$LIBRA/shaders" "$STAGE/"
cp "$ROOT/naomi/tools/diorama/diorama.html" "$STAGE/" # (the launcher's Tools: Scene diorama; without it no saved scene is listed)
# (linked in, all but SDL3.dll and Windows' own: anything else here is a mistake)
for program in "$STAGE"/*.exe "$STAGE"/*.dll; do
    if "$LLVM_MINGW/bin/x86_64-w64-mingw32-objdump" -p "$program" | grep 'DLL Name:' | grep -viE 'SDL3|KERNEL32|ntdll|bcrypt|msvcrt|USER32|SHELL32|ADVAPI32|ole32|api-ms-|GDI32|IMM32|WINMM|VERSION|SETUPAPI|OLEAUT32|COMDLG32|WS2_32|IPHLPAPI|WINHTTP|userenv|OPENGL32'; then
        fail "$(basename "$program") needs a DLL that is not in the folder"
    fi
done
echo "$VERSION" > "$STAGE/version.txt" # (the games read it: frontend/app_version.h)
tools/release/build_id.sh "$STAGE" > "$STAGE/build.txt" # (frontend/player_backup.h)
cp LICENSE "$STAGE/LICENSE.txt"
cp THIRD_PARTY_NOTICES.md "$STAGE/"
cp naomi/THIRD_PARTY_NOTICES.md "$STAGE/THIRD_PARTY_NOTICES-naomi.md"
cp licenses/* "$STAGE/licenses/"
cp docs/TESTERS.md "$STAGE/README.md"
cp docs/SETS.md docs/ACCURACY.md CHANGELOG.md "$STAGE/"
cp "$SDL_SOURCE/LICENSE.txt" "$STAGE/licenses/SDL3-zlib.txt"
cp "$LIBRA/librashader-LICENSE.md" "$STAGE/licenses/librashader-MPL-2.0.txt"
cp "$LIBRA/librashader-LICENSE-GPL.md" "$STAGE/licenses/librashader-GPL-3.0.txt"
cp "$DEPS/xz-$XZ_VERSION/COPYING.0BSD" "$STAGE/licenses/liblzma-0BSD.txt"
cp "$(ls /usr/share/doc/libz-mingw-w64*/copyright | head -1)" "$STAGE/licenses/zlib.txt"
cp "$LLVM_MINGW/x86_64-w64-mingw32/share/mingw32/COPYING.MinGW-w64-runtime.txt" "$LLVM_MINGW/x86_64-w64-mingw32/share/mingw32/COPYING.winpthreads.txt" "$STAGE/licenses/"
cp "$LLVM_MINGW/LICENSE.TXT" "$STAGE/licenses/LLVM-runtime.txt"
python3 recomp-common/launcher/make_update.py "$STAGE" "build/windows/MARE-$SYSTEM.zip" --platform "$SYSTEM" --version "$VERSION"
tools/release/starter.sh "$STAGE" build/windows "$SYSTEM" "$VERSION" # (the same without a game: MARE-starter-$SYSTEM.zip)
