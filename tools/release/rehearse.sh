#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# A release rehearsed on this system before it is given out, from the packages themselves: nothing on the network but the covers, no
# window shown, and nothing outside WORK written.
#   tools/release/rehearse.sh OLD NEW WORK ROMS [GAMES]
# OLD, NEW: two packages of different versions (MARE-macOS.zip, MARE-linux-*.tar.gz, MARE-windows-x64.zip), each with its
# update-*.txt beside it; for a first release OLD is one made for this. WORK: a folder this makes. ROMS: a folder with every game's
# set. GAMES: the ones to start ("tekken3 ikaruga shienryu"). Windows: from WSL, WORK on one of Windows' own drives.
# It needs about four times an unpacked package in WORK. Checked, in order:
#   inside     no game file, save, cover or personal path in NEW; its licences, notices and papers; every game's program; what it runs on
#   first      an empty home: every set in ROMS found; the problem report made; bad sets refused, and the reason said
#   play       GAMES start from the launcher and still run after 20 seconds, their log written
#   update     try_update.sh with that home: a damaged download, a good one, everything of the player's kept
#   reopen     the launcher, run for real, updates itself, ends, and the new version runs in its place
# ONLY="a b": packages with those games alone, a test's. STEPS="inside first": those alone. Each says ok or FAILED; the end says how many failed. The pictures in WORK are to be looked at.
set -u
here=$(cd "$(dirname "$0")/../.." && pwd)
[ $# -ge 4 ] || { sed -n '5,20s/^# \{0,1\}//p' "$0"; exit 2; }
full() { echo "$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"; }
old=$(full "$1") new=$(full "$2") roms=$(full "$4") games=${5:-tekken3 ikaruga shienryu}
steps=${STEPS:-inside first play update reopen}
[ ! -e "$3" ] || { echo "error: $3 is there already" >&2; exit 1; }
mkdir -p "$3/old" "$3/new"; work=$(full "$3")
failed=0
ok() { echo "ok: $*"; }
bad() { echo "FAILED: $*"; failed=$((failed + 1)); }
stop() { echo "FAILED: $*"; exit 1; }
wanted() { case " $steps " in *" $1 "*) echo "== $1"; return 0 ;; *) return 1 ;; esac; }

exe=""
at() { echo "$1"; }
url() { echo "file://$1"; }
case "$new" in
    *macOS.zip) platform=macos top=MARE.app programs=Contents/MacOS papers=Contents/Resources ;;
    *linux-x86_64.tar.gz) platform=linux-x86_64 top=MARE programs=. papers=. ;;
    *linux-arm64.tar.gz) platform=linux-arm64 top=MARE programs=. papers=. ;;
    *windows-x64.zip) platform=windows-x64 top=MARE programs=. papers=. exe=.exe
        at() { wslpath -m "$1"; }
        url() { echo "file:///$(wslpath -m "$1")"; } ;;
    *) stop "$new is not a package of MARE's" ;;
esac
list=update-$platform.txt
for package in old new; do
    eval "archive=\$$package"
    [ -f "$(dirname "$archive")/$list" ] || stop "no $list beside $archive"
    case "$archive" in
        *.tar.gz) tar -xzf "$archive" -C "$work/$package" ;;
        *) if [ $platform = macos ]; then ditto -x -k "$archive" "$work/$package"; else unzip -q "$archive" -d "$work/$package"; fi ;;
    esac || stop "$archive does not unpack"
done
app=$work/new/$top
version=$(tr -d '\r\n' < "$app/$papers/version.txt")
echo "$platform, version $version (before it: $(tr -d '\r\n' < "$work/old/$top/$papers/version.txt"))"

# No window, no sound. (Linux: SDL's offscreen driver, on which the games' Vulkan works; Windows: the launcher needs none)
export SDL_MAC_BACKGROUND_APP=1 SDL_AUDIO_DRIVER=dummy MARE_HIDDEN_WINDOW=1
export WSLENV=MARE_HOME:MARE_HIDDEN_WINDOW:SDL_VIDEO_DRIVER:SDL_RENDER_DRIVER:SDL_AUDIO_DRIVER:SDL_GAMECONTROLLER_IGNORE_DEVICES:RECOMP_UPDATE_RELEASES
case $platform in linux-*) export SDL_VIDEO_DRIVER="${SDL_VIDEO_DRIVER:-offscreen}" SDL_RENDER_DRIVER=software ;; windows-x64) export SDL_VIDEO_DRIVER=dummy ;; esac
launcher() { # home, picture, presses
    MARE_HOME="$(at "$1")" "$app/$programs/mare-launcher$exe" --screenshot "$(at "$work/$2")" --size 1000x700 --press "$3" > "$work/$2.log" 2>&1 < /dev/null
}
# Running from the folder $1, the program $2: their process numbers. Only what this started is ever ended.
running() {
    if [ $platform = windows-x64 ]; then
        # (by its whole path: the player's own MARE may be running too)
        powershell.exe -NoProfile -Command "Get-Process -Name '$2' -ErrorAction SilentlyContinue | Where-Object { \$_.Path -like '$(wslpath -w "$1")\\*' } | ForEach-Object { \$_.Id }" 2> /dev/null < /dev/null | tr -d '\r'
    else pgrep -f "^$1/($programs/)?$2( |\$)" | tr '\n' ' '; fi # (Linux: started as MARE/./NAME or as MARE/NAME)
}
end() { # (asked to end; made to, if it is still there after 5 seconds)
    for signal in TERM TERM TERM TERM TERM KILL; do
        pids=$(running "$1" "$2"); [ -n "$pids" ] || return 0
        for pid in $pids; do if [ $platform = windows-x64 ]; then taskkill.exe /f /pid "$pid" > /dev/null 2>&1; else kill -$signal "$pid" 2> /dev/null; fi; done
        sleep 1
    done
}

if wanted inside; then
    found=$(cd "$app" && find . -type f | grep -iE '\.(zip|7z|rar|chd|cue|gdi|bin|rom|key|pic|sav|state|nv|eep|dat|replay|ini|pdb|DS_Store)$|/\._|/covers?/|/roms?/|/work/' | head -5)
    if [ -z "$found" ]; then ok "no game file, save, cover or setting in it"; else bad "these should not be in it: $found"; fi
    # (paths of whoever built it, private addresses, sessions; /home/runner is the Windows compiler's own maker's, in its C++ library)
    found=$(cd "$app" && LC_ALL=C grep -raoE '/Users/[a-z]+|/home/[a-z]+|/private/tm[p]|/Volume[s]/|[A-Z]:\\Users\\[A-Za-z]+|192\.168\.[0-9]|claude\.ai' . | tr -d '\0' | grep -v ':/home/runner$' | sed 's/^\([^:]*\):.*/\1/' | sort -u | head -5)
    if [ -z "$found" ]; then ok "no personal path or private address in any file"; else bad "a personal path or private address in: $(echo "$found" | tr '\n' ' ')"; fi
    missing=""
    for file in LICENSE THIRD_PARTY_NOTICES.md THIRD_PARTY_NOTICES-naomi.md; do [ -f "$app/$papers/$file" ] || [ -f "$app/$papers/$file.txt" ] || missing="$missing $file"; done
    for file in "$here"/licenses/*; do [ -f "$app/$papers/licenses/$(basename "$file")" ] || missing="$missing licenses/$(basename "$file")"; done
    # (the Mac's archive is the app alone: its papers are beside it)
    for file in README.md SETS.md CHANGELOG.md; do [ -f "$app/$file" ] || [ -f "$(dirname "$new")/$file" ] || missing="$missing $file"; done
    if [ -z "$missing" ]; then ok "licences, notices and papers"; else bad "missing:$missing"; fi
    missing="" count=0
    for cfg in "$here"/games/*/game.cfg "$here"/naomi/games/*/game.cfg; do
        id=$(basename "$(dirname "$cfg")")
        case " ${ONLY:-$id} " in *" $id "*) ;; *) continue ;; esac
        count=$((count + 1))
        [ -f "$app/$programs/$id$exe" ] || missing="$missing $id"
    done
    if [ -z "$missing" ]; then ok "a program for each of the $count games"; else bad "no program for:$missing"; fi
    if [ -s "$app/$papers/build.txt" ]; then ok "build $(cat "$app/$papers/build.txt")"; else bad "no build.txt: the backups of settings would not know a new build"; fi
    [ -d "$app/$papers/shaders" ] || [ -d "$app/shaders" ] || bad "no shaders"
    [ -f "$app/$papers/diorama.html" ] || [ -f "$app/diorama.html" ] || bad "no scene viewer (diorama.html)"
    case $platform in
        macos)
            if codesign --verify --deep --strict "$app"; then ok "the signature holds"; else bad "the signature does not hold"; fi
            needs=$(/usr/libexec/PlistBuddy -c "Print LSMinimumSystemVersion" "$app/Contents/Info.plist") newer=""
            for file in "$app/Contents/MacOS/"* "$app/Contents/Frameworks/"*; do
                has=$(vtool -show-build "$file" 2> /dev/null | awk '$1 == "minos" {print $2; exit}')
                [ "$(printf '%s\n%s\n' "$has" "$needs" | sort -V | tail -1)" = "$needs" ] || newer="$newer $(basename "$file")"
            done
            if [ -z "$newer" ]; then ok "all of it runs on macOS $needs, as it says"; else bad "need a newer macOS than $needs:$newer"; fi ;;
        linux-*)
            if command -v objdump > /dev/null; then
                glibc=$(for file in "$app"/*; do [ -f "$file" ] && objdump -T "$file" 2> /dev/null; done | grep -oE 'GLIBC_[0-9.]+' | sort -uV | tail -1)
                if [ "$(printf 'GLIBC_2.38\n%s\n' "$glibc" | sort -V | tail -1)" = GLIBC_2.38 ]; then ok "needs $glibc (docs/TESTERS.md says 2.38)"; else bad "needs $glibc: more than docs/TESTERS.md says"; fi
            fi ;;
    esac
fi

# The problem report, asked for as a player does (the cog, Help, then Save: their places at this size); $1 a home, $2 a picture, $3 a
# folder dropped on the window first
report() {
    drop=""; [ -z "$3" ] || drop="%$(at "$3");"
    launcher "$1" "$2" "....$drop....................@49,654;()......@166,503;()................@872,282;()........"
    if [ -f "$1/problem log.txt" ]; then return 0; fi
    bad "no problem report was made: see $2.png"; return 1
}
home=$work/home
mkdir -p "$home"
if wanted first; then
    launcher "$home" first-empty "........"
    if report "$home" first-found "$roms"; then
        said=$(grep '^Games with a ROM set: ' "$home/problem log.txt" | tr -d '\r' | sed 's/.*: //')
        if [ -n "$said" ] && [ "${said% of *}" = "${said#* of }" ]; then ok "an empty home: a set found for $said games"; else
            bad "sets found for $said games"; sed -n "/can't be used/,/^\$/p" "$home/problem log.txt" | head -20; fi
        if LC_ALL=C grep -qE '/Users/[a-z]|/home/[a-z]|:\\Users\\' "$home/problem log.txt"; then bad "a home folder's name is in the problem report"; else ok "the problem report names no home folder"; fi
        if LC_ALL=C grep -qE '(^|[^0-9.])((10|127)\.[0-9]+|192\.168|172\.(1[6-9]|2[0-9]|3[01]))\.[0-9]+\.[0-9]+([^0-9.]|$)' "$home/problem log.txt"; then bad "an address is in the problem report"; else ok "the problem report has no home network's address"; fi
        echo "covers so far: $(find "$home/covers" -type f 2> /dev/null | wc -l | tr -d ' ')"
    fi
    # Bad sets: half an archive, a GD-ROM game without its disc, a set under another name
    mkdir -p "$work/bad/roms" "$work/bad/home"
    zip=$(find -L "$roms" -maxdepth 2 -name tekken3.zip | head -1)
    if [ -n "$zip" ]; then head -c 3000000 "$zip" > "$work/bad/roms/tekken3.zip"; cp "$zip" "$work/bad/roms/My Tekken 3.zip"; fi
    zip=$(find -L "$roms" -maxdepth 2 -name ikaruga.zip | head -1)
    [ -z "$zip" ] || cp "$zip" "$work/bad/roms/ikaruga.zip"
    if report "$work/bad/home" first-bad "$work/bad/roms"; then
        for name in "Tekken 3" Ikaruga; do
            line=$(sed -n "/can't be used/,\$p" "$work/bad/home/problem log.txt" | grep "^  $name: " | head -1)
            if [ -n "$line" ]; then ok "refused:$line"; else bad "$name's bad set was not refused with a reason"; fi
        done
        grep -q '^Games with a ROM set: 0 of' "$work/bad/home/problem log.txt" || bad "a bad set was taken"
    fi
fi

if wanted play; then
    for id in $games; do
        MARE_HOME="$(at "$home")" "$app/$programs/mare-launcher$exe" --play "$id" > "$work/play-$id.log" 2>&1 < /dev/null &
        n=0; while [ -z "$(running "$app" "$id")" ] && [ $n -lt 60 ]; do n=$((n + 1)); sleep 1; done
        sleep 20
        if [ -n "$(running "$app" "$id")" ] && [ -s "$home/$id/logs/game.log" ]; then ok "$id starts and runs"; else bad "$id does not run: $(tail -2 "$home/$id/logs/game.log" "$work/play-$id.log" 2> /dev/null | tr '\n' ' ')"; fi
        end "$app" "$id"; end "$app" mare-launcher; wait
    done
fi

if wanted update; then
    if NEW_ARCHIVE="$new" NEW_LIST="$(dirname "$new")/$list" OLD_LIST="$(dirname "$old")/$list" "$here/tools/release/try_update.sh" "$work/old/$top" "$work/new/$top" "$work/update" "$home"; then ok "the update"; else bad "the update"; fi
fi

if wanted reopen; then
    [ -f "$work/update/release/releases.json" ] || stop "reopen needs the update step before it"
    rm -rf "$work/reopen"; mkdir "$work/reopen"; app=$work/reopen/$top
    if [ $platform = macos ]; then cp -Rc "$work/old/$top" "$app"; else cp -a "$work/old/$top" "$app"; fi
    press=$(for _ in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25 26 27 28 29 30; do printf '@916,90;()............'; done)
    MARE_HOME="$(at "$home")" SDL_VIDEO_DRIVER=dummy SDL_RENDER_DRIVER=software RECOMP_UPDATE_RELEASES="$(url "$work/update/release/releases.json")" \
        "$app/$programs/mare-launcher$exe" --size 1000x700 --press "$press" > "$work/reopen.log" 2>&1 < /dev/null &
    # A small update can finish before the first poll. Save the launch PID
    # immediately. WSL's child PID belongs to the bridge, not the Windows app.
    first=$!
    if [ "$platform" = windows-x64 ]; then
        sleep 3
        first=$(running "$app" mare-launcher | tr -d ' \n')
    fi
    echo "launcher before update: $first"
    n=0
    while [ "$n" -lt 300 ]; do
        now=$(running "$app" mare-launcher | tr -d ' \n')
        if [ -n "$now" ] && [ "$now" != "$first" ] &&
            [ "$(tr -d '\r\n' < "$app/$papers/version.txt")" = "$version" ]; then
            break
        fi
        n=$((n + 1)); sleep 1
    done
    sleep 5; now=$(running "$app" mare-launcher | tr -d ' \n')
    echo "launcher after update: $now"
    if [ "$n" -lt 300 ] && [ -n "$first" ] && [ -n "$now" ] && [ "$now" != "$first" ] && cmp -s "$app/$programs/mare-launcher$exe" "$work/new/$top/$programs/mare-launcher$exe"; then
        ok "the launcher ended, and version $version runs in its place"
    else bad "the launcher did not reopen as $version (before: $first; now: $now): see reopen.log"; fi
    end "$app" mare-launcher; wait
fi
echo
if [ $failed = 0 ]; then echo "rehearsed on $platform: nothing failed. Look at the pictures in $work and $work/update"; else echo "rehearsed on $platform: $failed failed"; exit 1; fi
