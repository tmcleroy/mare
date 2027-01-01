#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# A release's files for the Mac, from an app tools/make_app.sh made: MARE-macOS.zip, and update-macos.txt, what a launcher
# updates itself from (docs/UPDATES.md); and the same without a game, MARE-starter-macOS.zip and update-macos-starter.txt (starter.sh).
# All four go to the release; nothing is uploaded here.
#   VERSION=0.1.0-alpha.1 UPDATE_REPO=owner/name SDL3_DIR=... tools/make_app.sh
#   tools/release/macos.sh [APP] [OUT]        (build/app/MARE.app, build/release)
# The version is the app's own. Refused: an app whose signature or versions are not in order, or that updates from nowhere.
set -eu
cd "$(dirname "$0")/../.."
APP=${1:-build/app/MARE.app}
OUT=${2:-build/release}
fail() { echo "error: $*" >&2; exit 1; }
VERSION=$(/usr/libexec/PlistBuddy -c "Print CFBundleShortVersionString" "$APP/Contents/Info.plist")
codesign --verify --deep --strict "$APP" || fail "$APP's signature does not hold"
[ "$(cat "$APP/Contents/Resources/version.txt" 2> /dev/null)" = "$VERSION" ] || fail "version.txt, which the games read, is not $VERSION"
[ -d "$APP/Contents/Resources/licenses" ] || fail "no licences in it: made by an older tools/make_app.sh"
grep -qaF "$VERSION" "$APP/Contents/MacOS/mare-launcher" || fail "the launcher is not version $VERSION"
grep -qaF "/releases?per_page=" "$APP/Contents/MacOS/mare-launcher" || fail "the launcher was built without UPDATE_REPO: it would never see a new version"
# (a program that has the version in it is downloaded again with each release, changed or not)
for program in "$APP/Contents/MacOS/"*; do
    case "$program" in */mare-launcher) continue ;; esac
    # (the launcher installs single programs outside the app, where nothing beside them is found)
    if otool -L "$program" | grep -q '@executable_path\|@loader_path\|@rpath'; then fail "$(basename "$program") needs a library of the app's: it wouldn't start when installed by itself"; fi
    if grep -qaF "$VERSION" "$program"; then echo "note: $(basename "$program") has the version in it: every update downloads it" >&2; fi
done
python3 recomp-common/launcher/make_update.py "$APP" "$OUT/MARE-macOS.zip" --platform macos --version "$VERSION"
tools/release/starter.sh "$APP" "$OUT" macos "$VERSION"
# (the Mac's archive is the app alone: what a player reads goes beside it)
cp docs/TESTERS.md "$OUT/README.md"
cp docs/SETS.md docs/ACCURACY.md CHANGELOG.md "$OUT/"
