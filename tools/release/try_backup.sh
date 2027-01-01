#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# The backups of a player's settings and saves (frontend/player_backup.h) tried with a real launcher, in a folder of its own:
# nothing of the player's is read or written, nothing is on the network, no window is shown.
#   tools/release/try_backup.sh APP WORK       (APP: MARE.app, or an unpacked MARE folder; WORK: a folder this makes)
# Portable mode is used, so that the folders are laid out as a player's are, the ones of the launchers of before too. Tried: another
# build's first start; the same again; a build gone back to; the fault of 2026-12-15 (folders joined over fresh defaults), put
# back byte for byte; and a disk folder that can't be written to. Windows: from WSL, WORK on one of Windows' own drives.
set -eu
[ $# -eq 2 ] || { sed -n '5,10s/^# \{0,1\}//p' "$0"; exit 2; }
[ ! -e "$2" ] || { echo "error: $2 is there already" >&2; exit 1; }
mkdir -p "$2"; work=$(cd "$2" && pwd); top=$(basename "$1"); app=$work/$top
if command -v shasum > /dev/null; then sum="shasum -a 256"; else sum=sha256sum; fi
programs=. words=. exe=""
[ "${top%.app}" = "$top" ] || { programs=Contents/MacOS words=Contents/Resources; }
[ ! -f "$1/$programs/mare-launcher.exe" ] || exe=.exe
mkdir -p "$app/$programs" "$app/$words"; cp "$1/$programs/mare-launcher$exe" "$app/$programs/"
for more in "$1/$programs/"*.dll "$1/../$programs/"libSDL3*; do [ ! -f "$more" ] || cp "$more" "$app/$programs/"; done
[ ! -d "$1/Contents/Frameworks" ] || cp -R "$1/Contents/Frameworks" "$app/Contents/"
[ ! -f "$1/Contents/Info.plist" ] || cp "$1/Contents/Info.plist" "$app/Contents/"
echo 0.1.0-try > "$app/$words/version.txt"
if [ "${top%.app}" = "$top" ]; then beside=$app; else beside=$work; fi
: > "$beside/portable.txt"; user=$beside/user; mare=$user/MARE
export SDL_MAC_BACKGROUND_APP=1 SDL_AUDIO_DRIVER=dummy
case "$(uname -s)$exe" in Linux) export SDL_VIDEO_DRIVER="${SDL_VIDEO_DRIVER:-offscreen}" SDL_RENDER_DRIVER=software ;; Linux.exe) export SDL_VIDEO_DRIVER=dummy WSLENV=SDL_VIDEO_DRIVER:SDL_AUDIO_DRIVER:SDL_GAMECONTROLLER_IGNORE_DEVICES ;; esac
fail() { echo "FAILED: $*" >&2; exit 1; }
unset MARE_HOME || true
start() { # build, picture
    echo "$1" > "$app/$words/build.txt"
    out=$work/$2; [ -z "$exe" ] || out=$(wslpath -m "$out")
    "$app/$programs/mare-launcher$exe" --screenshot "$out" --size 1000x700 --press "............" > "$work/$2.log" 2>&1 < /dev/null || fail "the launcher ended with $? ($2)"
}
backups() { find "$mare/Backups" -mindepth 2 -maxdepth 2 -name finished.txt 2> /dev/null | wc -l | tr -d ' '; }
newest() { ls -t "$mare/Backups" | while read -r one; do [ ! -f "$mare/Backups/$one/finished.txt" ] || { echo "$one"; break; }; done; }
# (every file of the player's but what is made again by itself, and what the launcher writes as it opens)
list() { (cd "$user" && find . -type f ! -path '*/Backups/*' ! -path '*/logs/*' ! -path '*/covers/*' ! -path '*/shaders/*' ! -name '*-cache.txt' ! -path './MARE/launcher.ini' | LC_ALL=C sort | tr '\n' '\0' | xargs -0 $sum); }
game() { # folder, a word
    mkdir -p "$1/saves/replays"
    printf '[video]\nscale=3\n[note]\nof=%s\n' "$2" > "$1/settings.ini"
    head -c 40000 /dev/urandom > "$1/saves/sram.bin"; head -c 3000000 /dev/urandom > "$1/saves/state1.bin"; echo "$2" > "$1/saves/replays/a.rep"
}
mkdir -p "$mare"
printf '[mare]\nlook=light\n' > "$mare/launcher.ini"
mkdir -p "$mare/collections"
echo '{"kind": "collection", "name": "Friday night", "order": 1, "games": ["tekken3"], "rail": true, "home": true, "later": 1}' > "$mare/collections/friday.json"
echo '{"kind": "view", "name": "Shmups", "order": 2, "from": "all", "in": {"g": ["Shoot '"'"'em up"]}, "sort": "released"}' > "$mare/collections/shmups.json"
game "$mare/Games/Tekken 3" new-place
game "$user/Ikaruga" old-place
game "$user/Shienryu" old-place
list > "$work/before.txt"

start one 1-first
[ "$(backups)" = 1 ] || fail "the first start made $(backups) backups"
first=$(newest)
for file in "player/launcher.ini" "player/collections/friday.json" "player/collections/shmups.json" "player/Games/Tekken 3/saves/state1.bin" "beside/Ikaruga/settings.ini" "beside/Shienryu/saves/sram.bin"; do
    [ -f "$mare/Backups/$first/$file" ] || fail "$file is not in the backup"
done
[ -d "$mare/Games/Ikaruga" ] && [ ! -d "$user/Ikaruga" ] || fail "the launcher did not join the folder beside: this test no longer shows what it is for"
echo "ok: a build's first start made a backup before it moved anything"
start one 2-again
[ "$(backups)" = 1 ] || fail "the same build made another"
echo "ok: the same build makes no other"
echo changed > "$mare/Games/Tekken 3/settings.ini"
start two 3-newer; echo "changed again" > "$mare/Games/Tekken 3/settings.ini"; start one 4-back
[ "$(backups)" = 3 ] || fail "a newer build and one gone back to: $(backups) backups, not 3"
echo "ok: another build, and an older one gone back to, each make one"
# The new version that lost everything: fresh defaults, played, and the folders joined over them
rm -rf "$mare/Games"; mkdir -p "$mare/Games/Ikaruga/logs" "$mare/Games/Tekken 3" "$user/Ikaruga"
echo defaults > "$mare/Games/Ikaruga/settings.ini"; echo played > "$mare/Games/Ikaruga/logs/game.log"; echo defaults > "$mare/Games/Tekken 3/settings.ini"; echo defaults > "$mare/launcher.ini"
echo '{"kind": "collection", "name": "Other", "games": []}' > "$mare/collections/friday.json"; mv "$mare/collections/shmups.json" "$mare/collections/since.json"
start three 5-harmed
printf '%s\n*\n' "$first" > "$mare/Backups/restore.txt"
start three 6-restored
[ ! -f "$mare/Backups/restore.txt" ] || fail "the restore was not done"
# (this launcher has then joined the folders beside, as on the first start: they are where they belong)
[ ! -d "$user/Ikaruga" ] || fail "the folder put back beside was not brought in"
for one in Ikaruga Shienryu; do mkdir -p "$user"; mv "$mare/Games/$one" "$user/$one"; done
list > "$work/after.txt"
cmp -s "$work/before.txt" "$work/after.txt" || { diff "$work/before.txt" "$work/after.txt" | head; fail "not as it was"; }
grep -q 'look=light' "$mare/launcher.ini" || grep -q 'look = light' "$mare/launcher.ini" || fail "launcher.ini was not put back"
echo "ok: 2026-12-15's fault put back, every byte, the collections and saved views too"
wait_for() { n=0; while [ ! -f "$1" ]; do n=$((n + 1)); [ $n -lt 60 ] || fail "no $1"; sleep 1; done; }
press() { # picture
(
    [ -n "$exe" ] || export SDL_VIDEO_DRIVER="${SDL_VIDEO_DRIVER:-dummy}" SDL_RENDER_DRIVER=software
    export MARE_TRY_RESTORE=1 WSLENV="${WSLENV:-}:MARE_TRY_RESTORE"
    out=$work/$1; [ -z "$exe" ] || out=$(wslpath -m "$out")
    "$app/$programs/mare-launcher$exe" --screenshot "$out" --size 1000x700 \
        --press "....@50,655;()........@184,455;()............@867,276;()........@867,340;()........@858,508;()........()............" > "$work/$1.log" 2>&1 < /dev/null || true
) & # (WSL waits for the launcher that one starts too)
}
# The Settings page's own button, clicked: Settings, Backups, Choose, the newest, Restore, Press again. The launcher ends, and the one it
# starts (with no screen: it is an ordinary one, and stays) puts back what was deleted
sum_of() { [ ! -f "$1" ] || $sum < "$1" | cut -c1-64; }
state="$mare/Games/Tekken 3/saves/state1.bin" was=$(sum_of "$mare/Games/Tekken 3/saves/state1.bin")
start five 8-before
rm -rf "$mare/Games/Tekken 3"
# (HOLD: build/player_backup_test, two of which stand for two games running, that the launcher did not start: nothing is put back)
if [ -n "${HOLD:-}" ]; then
    home=$mare; [ -z "$exe" ] || home=$(wslpath -m "$mare")
    "$HOLD" --hold "$home" 60 & one=$!
    "$HOLD" --hold "$home" 60 & two=$!
    sleep 2; press 9-running; wait_for "$work/9-running.png"
    [ ! -d "$mare/Games/Tekken 3" ] && [ ! -f "$mare/Backups/restore.txt" ] || fail "something was put back under a game that runs"
    wait $one $two
    echo "ok: with two games running Restore does nothing (9-running.png must say to quit the game)"
fi
press 9-pressed
n=0; while [ "$(sum_of "$state")" != "$was" ] && [ $n -lt 150 ]; do n=$((n + 1)); sleep 1; done
sleep 2
if [ -n "$exe" ]; then
    powershell.exe -NoProfile -Command "Get-Process -Name mare-launcher -ErrorAction SilentlyContinue | Where-Object { \$_.Path -like '$(wslpath -w "$app")\\*' } | Stop-Process -Force" < /dev/null
else
    pkill -f "^$app/(\./)?($programs/)?mare-launcher" || true # (an unpacked folder's starts again without the ./)
fi
[ "$(sum_of "$state")" = "$was" ] || fail "the Restore button did not put the game back (9-pressed.png)"
echo "ok: the Restore button: the launcher started again and put the game back"
# No backup possible: said, nothing moved, and the launcher opens
if [ -z "$exe" ] && [ "$(id -u)" != 0 ]; then
    mkdir -p "$user"; [ -d "$user/Ikaruga" ] || mv "$mare/Games/Ikaruga" "$user/Ikaruga"
    mv "$mare/Backups" "$work/kept"; : > "$mare/Backups"
    start four 7-none
    grep -q '^backup: none could be made' "$work/7-none.log" || fail "it did not say that no backup could be made"
    [ -d "$user/Ikaruga" ] || fail "a folder was moved without a backup"
    echo "ok: with no backup possible nothing is moved (7-none.png must say so)"
fi
# Portable mode's first start still asks whether to copy what the system's folder has (Linux: SDL shows its question with zenity,
# asked for x11 with no display it opens nothing else; here a stand-in that keeps the question and answers "Copy them"; the system's folder is one of this test's)
if [ "$(uname -s)$exe" = Linux ]; then
    mkdir -p "$work/first" "$work/bin" "$work/system/MARE/Games/Tekken 3/saves"; cp -R "$app" "$work/first/MARE"; rm -rf "$work/first/MARE/user"
    printf '[mare]\nlook=light\n' > "$work/system/MARE/launcher.ini"; echo kept > "$work/system/MARE/Games/Tekken 3/saves/a.bin"
    printf '#!/bin/sh\n[ "$1" = --version ] && { echo 4.0.0; exit; }\necho "$*" >> "%s"\necho "Copy them"\n' "$work/asked.txt" > "$work/bin/zenity"; chmod +x "$work/bin/zenity"
    echo '[]' > "$work/none.json"
    env -u WAYLAND_DISPLAY -u DISPLAY -u XDG_RUNTIME_DIR SDL_VIDEO_DRIVER=x11 PATH="$work/bin:$PATH" XDG_DATA_HOME="$work/system" RECOMP_UPDATE_RELEASES="file://$work/none.json" \
        timeout 15 "$work/first/MARE/mare-launcher" > "$work/first.log" 2>&1 < /dev/null || true
    grep -q "Copy what you have in your user folder there" "$work/asked.txt" 2> /dev/null || fail "portable mode's first start did not ask"
    [ "$(cat "$work/first/MARE/user/MARE/Games/Tekken 3/saves/a.bin" 2> /dev/null)" = kept ] || fail "portable mode's first start copied nothing"
    echo "ok: portable mode's first start asks, and copies the system folder's"
fi
echo "Look at the pictures in $work: 6-restored.png must say that the settings were put back"
