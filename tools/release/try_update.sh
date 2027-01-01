#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# A whole update tried on this machine, with nothing on the network and no window shown: a copy of OLD updates itself to NEW
# from a release made in a folder, by a press of the launcher's own Update button.
#   tools/release/try_update.sh OLD NEW WORK [HOME]
# OLD and NEW: two apps (macOS) or two MARE folders (Linux; Windows, from WSL, with WORK on one of Windows' own drives: /mnt/...)
# built with UPDATE_REPO, of different versions. WORK: a folder this
# makes. HOME: a player's folder to copy (settings, saves, replays, covers). Checked:
#   - with a damaged download, OLD is as it was; with a good one it is NEW, file for file, its signature holding (macOS)
#   - a file of the player's in the folder (Linux: rom/), and everything in their own folder, is as it was
#   - the new launcher opens. The pictures in WORK show each step.
set -eu
here=$(cd "$(dirname "$0")/../.." && pwd)
abs() { (cd "$1" && pwd); }
old=$(abs "$1") new=$(abs "$2") work=$3 player=${4:-}
[ ! -e "$work" ] || { echo "error: $work is there already" >&2; exit 1; }
mkdir -p "$work/release/old" "$work/release/new" "$work/player"
work=$(abs "$work")
launcher=mare-launcher
at() { echo "$1"; } # (a path as the launcher is given it)
url() { echo "file://$1"; }
if [ -f "$new/mare-launcher.exe" ]; then
    platform=windows-x64 archive=MARE-$platform.zip programs=. words=version.txt copy="cp -a" sum=sha256sum launcher=mare-launcher.exe
    at() { wslpath -m "$1"; }
    url() { echo "file:///$(wslpath -m "$1")"; }
elif [ "$(uname)" = Darwin ]; then
    platform=macos archive=MARE-macOS.zip programs=Contents/MacOS words=Contents/Resources/version.txt copy="cp -Rc" sum="shasum -a 256"
else
    case "$(uname -m)" in x86_64) platform=linux-x86_64 ;; *) platform=linux-arm64 ;; esac
    archive=MARE-$platform.tar.gz programs=. words=version.txt copy="cp -a" sum=sha256sum
fi
[ -z "$player" ] || cp -R "$player/." "$work/player/"
mkdir -p "$work/player/covers" "$work/player/Games/a-test/saves/replays"
echo "a save" > "$work/player/Games/a-test/saves/slot1.state"
echo "a replay" > "$work/player/Games/a-test/saves/replays/one.replay"
echo "a cover" > "$work/player/covers/a-test.txt"
[ -f "$work/player/launcher.ini" ] || printf '[game.tekken2]\nrom=/none/tekken2.zip\n' > "$work/player/launcher.ini"
cp "$work/player/launcher.ini" "$work/settings-before.ini"
was=$(cat "$old/$words") is=$(cat "$new/$words")
echo "from $was to $is"
# (rehearse.sh gives the packages' own archive and lists, so that what is tried is what would be given out)
make() {
    if [ "$2" = new ] && [ -n "${NEW_ARCHIVE:-}" ]; then
        cp "$NEW_ARCHIVE" "$work/release/new/$archive"; cp "$NEW_LIST" "$work/release/new/update-$platform.txt"; return
    elif [ "$2" = old ] && [ -n "${OLD_LIST:-}" ]; then
        cp "$OLD_LIST" "$work/release/old/update-$platform.txt"; return
    fi
    python3 "$here/recomp-common/launcher/make_update.py" "$1" "$work/release/$2/$archive" --platform $platform --version "$3"
}
make "$old" old "$was"
make "$new" new "$is"
rm -f "$work/release/old/$archive" # (only its list is read)
entry() {
    printf '{"tag_name":"v%s","draft":false,"prerelease":true,"html_url":"https://example.org/","assets":[{"name":"update-%s.txt","browser_download_url":"%s"}]}' \
        "$2" $platform "$(url "$work/release/$1/update-$platform.txt")"
}
printf '[%s,%s]' "$(entry new "$is")" "$(entry old "$was")" > "$work/release/releases.json"
app=$work/$(basename "$new")
# (a list of every file and its hash, but those the launcher itself writes as it opens)
list() { (cd "$1" && find . -type f ! -path './.update/*' ! -path './Backups/*' ! -name launcher.ini ! -name features-cache.txt ! -name rom-cache.txt ! -name player.txt | LC_ALL=C sort | tr '\n' '\0' | xargs -0 $sum); }
# (the presses: the Update button's place at this size, which fits the 1024 x 768 of SDL's screen for no screen, again and again as the look for a new version takes its time)
press=""
for _ in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20; do press="$press@916,90;()............"; done
# (Windows: SDL's video driver for no screen is asked for, as a session without a desktop, ssh's, may have no usable Direct3D)
[ $platform != windows-x64 ] || export SDL_VIDEO_DRIVER=dummy
launch() { # picture, presses
    # (WSLENV: which of them a Windows program is given)
    MARE_HOME="$(at "$work/player")" SDL_MAC_BACKGROUND_APP=1 SDL_AUDIO_DRIVER=dummy RECOMP_UPDATE_RELEASES="$(url "$work/release/releases.json")" \
        WSLENV=MARE_HOME:SDL_VIDEO_DRIVER:SDL_AUDIO_DRIVER:SDL_GAMECONTROLLER_IGNORE_DEVICES:RECOMP_UPDATE_RELEASES \
        "$app/$programs/$launcher" --screenshot "$(at "$work/$1")" --size 1000x700 --press "$2" > "$work/$1.log" 2>&1 < /dev/null || { echo "FAILED: the launcher ended with $? ($1)" >&2; exit 1; }
    # (Windows: the new version is a program of its own, started by the old one, which ends)
    n=0
    while [ $platform = windows-x64 ] && [ -n "$(powershell.exe -NoProfile -Command "Get-Process -Name mare-launcher -ErrorAction SilentlyContinue | Where-Object { \$_.Path -like '$(wslpath -w "$app")\\*' } | ForEach-Object { \$_.Id }" < /dev/null | tr -d '\r')" ]; do
        n=$((n + 1)); [ $n -lt 120 ] || { echo "FAILED: a launcher still runs after $1" >&2; exit 1; }
        sleep 1
    done
}
fail() { echo "FAILED: $*" >&2; exit 1; }
begin() {
    rm -rf "$app"; $copy "$old" "$app"
    [ $platform = macos ] || { mkdir "$app/rom"; echo "the player's" > "$app/rom/player.txt"; }
}
same() { list "$app" > "$work/here.txt"; list "$1" > "$work/there.txt"; cmp -s "$work/here.txt" "$work/there.txt" || { diff "$work/here.txt" "$work/there.txt" | head -5; fail "$2"; }; }

begin
list "$work/player" > "$work/player-before.txt"
launch 1-offered "........................"
same "$old" "looking changed the app"
# A damaged download: the bytes of the launcher, which every version changes, spoilt in the archive
cp "$work/release/new/$archive" "$work/whole"
at=$(awk '$1 == "file" && $NF ~ /mare-launcher(\.exe)?$/ {print $5 + 1000}' "$work/release/new/update-$platform.txt")
printf 'spoilt' | dd of="$work/release/new/$archive" bs=1 seek="$at" conv=notrunc 2> /dev/null
sleep 1; touch "$work/stamp"; sleep 1
# (one press, as the next would be Check now's; after a longer wait if the strip was not there yet: many games, a busy machine.
# The launcher's folder .update, made and taken away, says that the press did reach the button)
tried=
for wait in 60 240 700; do
    launch 2-damaged "$(printf "%${wait}s" | tr ' ' .)@916,90;()............"
    [ -z "$(find "$app" -maxdepth 0 -newer "$work/stamp")" ] || { tried=1; break; }
done
[ -n "$tried" ] || fail "no update was tried: see 2-damaged.png"
same "$old" "a damaged download changed the app"
mv "$work/whole" "$work/release/new/$archive"
echo "ok: a damaged download changed nothing (2-damaged.png must say that the update didn't work)"

begin
launch 3-updated "$press"
same "$new" "the updated app is not the new version's"
echo "ok: updated, file for file the new version's"
# (and what the player had was copied before: frontend/player_backup.h)
saved=$(find "$work/player/Backups" -path '*/player/Games/a-test/saves/slot1.state' 2> /dev/null | head -1)
[ -n "$saved" ] && [ "$(cat "$saved")" = "a save" ] && [ -f "${saved%/player/Games/*}/finished.txt" ] || fail "no backup of the player's settings and saves was made"
echo "ok: the player's settings and saves were backed up first"
[ $platform = macos ] || [ "$(cat "$app/rom/player.txt")" = "the player's" ] || fail "the player's own file is gone"
# (Windows: the launcher that was running can't be deleted while it runs; the new one takes the folder away as it opens)
[ $platform = windows-x64 ] || [ ! -e "$app/.update" ] || fail "the update left its folder"
if [ $platform = macos ]; then
    codesign --verify --deep --strict "$app" || fail "the updated app's signature does not hold"
    echo "ok: its signature holds"
fi
launch 4-new "................"
[ ! -e "$app/.update" ] || fail "the update's folder is still there after the new version opened"
list "$work/player" > "$work/player-after.txt"
cmp "$work/player-before.txt" "$work/player-after.txt" || fail "the player's folder changed"
while IFS= read -r line; do
    [ -z "$line" ] || grep -qxF -e "$line" "$work/player/launcher.ini" || fail "a setting is gone: $line"
done < "$work/settings-before.ini"
echo "ok: the new version opens; settings, saves, replays and covers as they were"
echo "look at $work/*.png"
