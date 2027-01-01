#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# One game's program installed, updated and played with the real launcher, on this Mac: a release is made of APP in a folder, the starter out of it
# is the player's, and nothing goes online. Pictures and logs are left in WORK.
#   tools/release/try_programs.sh APP WORK ROMS [GAME [NEW]]
# APP: tools/make_app.sh's, two games or more; GAME: one of them (tekken3); NEW: the app of a newer version, to which the starter then
# updates itself by a press of its Update button, with GAME and no other.
set -u
cd "$(dirname "$0")/../.."
full=${1%/} work=$2 roms=$3 game=${4:-tekken3} new=${5:-}
[ ! -e "$work" ] || { echo "error: $work is there already" >&2; exit 1; }
mkdir -p "$work/release" "$work/home"; work=$(cd "$work" && pwd)
version=$(cat "$full/Contents/Resources/version.txt")
failed=0
ok() { echo "ok: $*"; }
bad() { echo "FAILED: $*"; failed=$((failed + 1)); }
packages() { # app, version: into release/<version>, and the release on the list
    mkdir -p "$work/release/$2"
    python3 recomp-common/launcher/make_update.py "$1" "$work/release/$2/MARE-macOS.zip" --platform macos --version "$2" > /dev/null &&
        tools/release/starter.sh "$1" "$work/release/$2" macos "$2" > /dev/null 2>&1 || { echo "error: no packages"; exit 1; }
    python3 - "$work/release" << 'END'
import json, pathlib, sys
at = pathlib.Path(sys.argv[1])
(at / "releases.json").write_text(json.dumps([{"tag_name": "v" + v.name, "draft": False, "prerelease": True, "html_url": "https://example.org/",
    "assets": [{"name": f.name, "browser_download_url": f"file://{f}"} for f in sorted(v.iterdir())]} for v in sorted(at.iterdir()) if v.is_dir()]))
END
}
packages "$full" "$version"
ditto -x -k "$work/release/$version/MARE-starter-macOS.zip" "$work"
app=$work/MARE.app
echo "the full package: $(wc -c < "$work/release/$version/MARE-macOS.zip" | tr -d ' ') bytes; the starter: $(wc -c < "$work/release/$version/MARE-starter-macOS.zip" | tr -d ' ')"
codesign --verify --deep --strict "$app" && ok "the starter's signature holds" || bad "the starter's signature"
export RECOMP_UPDATE_RELEASES="file://$work/release/releases.json" SDL_MAC_BACKGROUND_APP=1 SDL_AUDIO_DRIVER=dummy MARE_HIDDEN_WINDOW=1 MARE_HOME="$work/home"
launcher() { "$app/Contents/MacOS/mare-launcher" --screenshot "$work/$1" --size "${3:-1280x800}" --press "$2" > "$work/$1.log" 2>&1 < /dev/null; }
launcher first.png "........%$roms;...................." && ok "the starter opens" || bad "the starter doesn't open: $work/first.png.log"
# (a program put where the launcher puts it, by the same code: tests/program_install_test.cpp)
"${INSTALLER:-build/program_install_test}" install "$work/home" "$app/Contents/MacOS" "$version" "$game" | grep -q '^installed' && ok "$game's program installed" || bad "$game's program"
cmp -s "$work/home/Programs/$game" "$full/Contents/MacOS/$game" && ok "the same file as the full app's" || bad "another file"
codesign --verify "$work/home/Programs/$game" && ok "its own signature holds" || bad "its signature"
codesign --verify --deep --strict "$app" && ok "and the app's still does" || bad "the app's signature after it"
launcher installed.png "...................." && ok "the launcher opens with it" || bad "the launcher with a program"
if [ -n "$new" ]; then
    new=${new%/} is=$(cat "$new/Contents/Resources/version.txt")
    packages "$new" "$is"
    ditto -x -k "$work/release/$is/MARE-starter-macOS.zip" "$work/new"
    press=""; for _ in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20; do press="$press@916,90;()............"; done # (as try_update.sh's)
    launcher offered.png "........................" 1000x700
    cmp -s "$work/home/Programs/$game" "$full/Contents/MacOS/$game" && ok "looking changed nothing" || bad "the look for a new version changed $game's program"
    launcher updated.png "$press" 1000x700
    diff -r "$app" "$work/new/MARE.app" > "$work/differs.txt" && ok "the starter is the new version's, file for file" || bad "the updated app: $work/differs.txt"
    codesign --verify --deep --strict "$app" && ok "its signature holds" || bad "the updated app's signature"
    launcher after.png "...................." 1000x700
    cmp -s "$work/home/Programs/$game" "$new/Contents/MacOS/$game" && ok "$game's program is the new version's" || bad "$game's program was not updated"
    [ "$(cd "$work/home/Programs" && echo *)" = "$game" ] && ok "and no other game came with it" || bad "in Programs: $(ls -A "$work/home/Programs")"
fi
[ $failed = 0 ] && echo "nothing failed: look at the pictures in $work" || { echo "$failed failed"; exit 1; }
