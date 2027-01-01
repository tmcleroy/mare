#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# The Linux build, for the processor it runs on (the Steam Deck and Steam Machine: x86_64), to try the games in:
# build/linux/MARE-linux-<processor>.tar.gz, a folder MARE/ with the launcher and every game's program beside it, and
# update-linux-<processor>.txt, what a launcher updates itself from (docs/UPDATES.md). A release: VERSION=... and
# UPDATE_REPO (tmcleroy/mare), the repository it will be in. Run on Linux from the repository's top, in the image another port's tools/release/Dockerfile makes.
#   SDL3_DIR=<a static SDL 3's lib/cmake/SDL3> [LIBRASHADER=<librashader.so>] [SHADERS=<its shader presets>] [JOBS=n]
#       [ALLOW_INTERPRETED=1] tools/release/linux.sh          (GAMES="a b", NAOMI_GAMES="c d" or none: those alone, for a test)
# RELEASE=1 (tools/release/release.sh): stops where a package to give out would lack something (a game, the shaders, the ST-V counts).
# The NAOMI and Atomiswave games' programs are taken from naomi/build/programs, made before this on the same system:
#   cd naomi && CMAKE_PREFIX_PATH=<the static SDL 3> LDFLAGS="-static-libstdc++ -static-libgcc" tools/translate_all.sh ROMS
# or, their translations made already, tools/build_programs.sh in its place
# (a game with no program there is left out, and said). ALLOW_INTERPRETED=1: a build for trying the games in, those not
# translated yet included; the launcher marks them.
# The ST-V games are compiled from counts of what ran in play, a tenth or more faster: STV_COUNTS (work/stv-counts-<system>.profdata, which
# tools/release/count_stv.sh makes; counts are made from the games, so never in the repository). Without that file they are built plainly.
# MARE/ holds only what is made here: unpack it over an install (tar xzf ... -C ~/Applications), so its rom/ stays.
set -eu
cd "$(dirname "$0")/../.."
: "${SDL3_DIR:?a static SDL 3 (its lib/cmake/SDL3 folder)}"
case "$(uname -m)" in
    aarch64 | arm64) SYSTEM=linux-arm64 ;; # (the launcher's name for it: update.cpp's platform())
    *) SYSTEM=linux-$(uname -m) ;;
esac
VERSION=${VERSION:-$(cat VERSION)}
BUILD=build/linux/$SYSTEM
STAGE=build/linux/stage/MARE
ids() { for cfg in "$1"/*/game.cfg; do basename "$(dirname "$cfg")"; done; }
GAMES=${GAMES:-$(ids games)}
NAOMI_GAMES=${NAOMI_GAMES:-$(ids naomi/games)}
[ "$NAOMI_GAMES" != none ] || NAOMI_GAMES=""
STV_COUNTS=${STV_COUNTS:-$PWD/work/stv-counts-$SYSTEM.profdata}
if [ -n "${RELEASE:-}" ]; then # (said before anything is built, not after an hour)
    [ -z "${ALLOW_INTERPRETED:-}" ] || { echo "error: a release has no interpreted games" >&2; exit 1; }
    [ -f "${LIBRASHADER:-}" ] && [ -d "${SHADERS:-}" ] || { echo "error: a release needs LIBRASHADER and SHADERS" >&2; exit 1; }
    [ -s "$STV_COUNTS" ] || { echo "error: no ST-V counts at $STV_COUNTS: tools/release/count_stv.sh makes them" >&2; exit 1; }
    for id in $NAOMI_GAMES; do
        [ -x "naomi/build/programs/$id" ] && [ -f "naomi/build/programs/$id.native" ] || { echo "error: no translated program for $id in naomi/build/programs: naomi/tools/build_programs.sh" >&2; exit 1; }
    done
fi
build() { # FOLDER LAUNCHER GAMES [OPTIONS OF CMAKE...]
    folder=$1 launcher=$2 games=$3; shift 3
    # (what is compiled is kept from one build to the next, a clean tree's too, where there is ccache)
    if command -v ccache > /dev/null; then set -- "$@" -DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache; fi
    cmake -S . -B "$folder" -G Ninja -DCMAKE_BUILD_TYPE=Release -DLAUNCHER="$launcher" -DGAMES="$(echo $games | tr ' ' ';')" -DREQUIRE_NATIVE="$([ -n "${ALLOW_INTERPRETED:-}" ] && echo OFF || echo ON)" -DSDL3_DIR="$SDL3_DIR" \
        -DMARE_VERSION="$VERSION" -DMARE_UPDATE_REPO="${UPDATE_REPO:-tmcleroy/mare}" \
        -DCMAKE_C_COMPILER="${CC:-clang}" -DCMAKE_CXX_COMPILER="${CXX:-clang++}" \
        -DCMAKE_EXE_LINKER_FLAGS="-static-libstdc++ -static-libgcc" "$@" > /dev/null
    # (what goes into the package alone: not the headless runners, nor in the second folder the other boards)
    [ "$launcher" = OFF ] || games="launcher $games"
    python3 tools/check_records.py "$folder" || true # (what it removes is made here)
    # shellcheck disable=SC2086
    cmake --build "$folder" -j"${JOBS:-4}" --target $games
}
counted= rest=
for id in $GAMES; do
    if grep -q '^board *= *stv' "games/$id/game.cfg"; then counted="$counted $id"; else rest="$rest $id"; fi
done
case "$STV_COUNTS" in /*) ;; *) STV_COUNTS=$PWD/$STV_COUNTS ;; esac
# (another clang's counts, or a damaged file: tried on nothing first, as the compiler stops at them)
if [ -n "$counted" ] && [ -n "$rest" ] && [ -s "$STV_COUNTS" ] && echo 'int nothing;' | "${CC:-clang}" "-fprofile-use=$STV_COUNTS" -x c -c - -o /dev/null; then
    echo "ST-V games compiled from the counts in $STV_COUNTS:$counted"
    build "$BUILD" ON "$rest"
    flags="-fprofile-use=$STV_COUNTS -Wno-profile-instr-unprofiled -Wno-profile-instr-out-of-date -Wno-backend-plugin"
    build "$BUILD-stv" OFF "$counted" -DNATIVE_OPTIMIZE=-O2 -DCMAKE_C_FLAGS="$flags" -DCMAKE_CXX_FLAGS="$flags"
else
    [ -z "$counted" ] || echo "ST-V games compiled plainly, so slower:$counted (no counts this compiler can read at $STV_COUNTS, or no other games asked for)"
    counted=
    build "$BUILD" ON "$GAMES"
fi
rm -rf build/linux/stage
mkdir -p "$STAGE"
cp "$BUILD/mare-launcher" "$STAGE/"
for id in $GAMES; do
    case " $counted " in *" $id "*) cp "$BUILD-stv/$id" "$STAGE/" ;; *) cp "$BUILD/$id" "$STAGE/" ;; esac
done
for id in $NAOMI_GAMES; do
    if [ -x "naomi/build/programs/$id" ]; then
        # (translate_all.sh writes the .native; without it the launcher would mark the game "Not native yet", and it may be)
        [ -f "naomi/build/programs/$id.native" ] || [ -n "${ALLOW_INTERPRETED:-}" ] || { echo "error: $id has no naomi/build/programs/$id.native: not known to be translated" >&2; exit 1; }
        cp "naomi/build/programs/$id" "$STAGE/"
    else
        echo "left out: $id has no program in naomi/build/programs" >&2
    fi
done
strip "$STAGE"/*
for program in "$STAGE"/*; do
    if readelf -d "$program" | grep NEEDED | grep 'libstdc++\|libgcc_s\|libSDL3'; then
        echo "error: $program needs a library the system may not have" >&2
        exit 1
    fi
done
echo "$VERSION" > "$STAGE/version.txt" # (the games read it: frontend/app_version.h)
tools/release/build_id.sh "$STAGE" > "$STAGE/build.txt" # (frontend/player_backup.h)
cp LICENSE THIRD_PARTY_NOTICES.md "$STAGE/"
cp naomi/THIRD_PARTY_NOTICES.md "$STAGE/THIRD_PARTY_NOTICES-naomi.md"
cp -R licenses "$STAGE/licenses"
cp docs/TESTERS.md "$STAGE/README.md"
cp docs/SETS.md docs/ACCURACY.md CHANGELOG.md "$STAGE/"
cp assets/icon/png/icon-256.png "$STAGE/icon.png"
cp naomi/tools/diorama/diorama.html "$STAGE/" # (the launcher's Tools: Scene diorama; without it no saved scene is listed)
[ -z "${LIBRASHADER:-}" ] || cp "$LIBRASHADER" "$STAGE/"
[ -z "${SHADERS:-}" ] || { tools/check_shaders.sh "$SHADERS" && cp -R "$SHADERS" "$STAGE/shaders"; }
python3 recomp-common/launcher/make_update.py "$STAGE" "build/linux/MARE-$SYSTEM.tar.gz" --platform "$SYSTEM" --version "$VERSION"
tools/release/starter.sh "$STAGE" build/linux "$SYSTEM" "$VERSION" # (the same without a game: MARE-starter-$SYSTEM.tar.gz)
