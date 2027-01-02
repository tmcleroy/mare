#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# The import of another app's settings, saves and the rest (launcher/src/player_import.h) tried with a real launcher, by its own
# button, in a folder of its own: nothing of the player's is written, nothing is on the network, no window is shown.
#   tools/release/try_import.sh LAUNCHER WORK [FROM]   (LAUNCHER: build/mare-launcher; WORK: a folder this makes; FROM: an app's
#                                                       folder, copied to stand for Spelunkomp's: else a small one made here)
# macOS and Linux.
set -eu
[ $# -ge 2 ] || { sed -n '4,8s/^# \{0,1\}//p' "$0"; exit 2; }
[ ! -e "$2" ] || { echo "error: $2 is there already" >&2; exit 1; }
mkdir -p "$2/app" "$2/home"; work=$(cd "$2" && pwd); mare=$work/app/user/MARE; old=$work/app/user/Spelunkomp
cp "$1" "$work/app/mare-launcher"; : > "$work/app/portable.txt"; echo 0.1.0-try > "$work/app/version.txt"; echo try > "$work/app/build.txt"
fail() { echo "FAILED: $*" >&2; exit 1; }
sums() { (cd "$1" && find . -type f -exec cksum {} + | LC_ALL=C sort); }
mkdir -p "$mare/Games/Ikaruga" "$work/app/user/Neogecomp"
printf '[features]\npreset=enhanced\n' > "$mare/Games/Ikaruga/settings.ini"
printf '[game.garou]\nrom=/x/garou.zip\n' > "$work/app/user/Neogecomp/launcher.ini"
if [ $# -gt 2 ]; then
    cp -Rc "$3" "$old" 2> /dev/null || cp -R "$3" "$old"
    rm -rf "$old/Backups"
else
    mkdir -p "$old/Games/Ikaruga/saves/replays" "$old/covers"
    printf '[game.ikaruga]\nrom=/x/ikaruga.zip\n[game.ket]\nrom=/x/ket.zip\n' > "$old/launcher.ini"
    printf '[features]\npreset=pure\n' > "$old/Games/Ikaruga/settings.ini"
    echo replay > "$old/Games/Ikaruga/saves/replays/a.rep"
fi
mkdir -p "$old/covers"; echo mine > "$old/covers/ikaruga.png"
sums "$old" > "$work/before.txt"
export HOME="$work/home" XDG_DATA_HOME="$work/home" SDL_MAC_BACKGROUND_APP=1 SDL_AUDIO_DRIVER=dummy SDL_VIDEO_DRIVER="${SDL_VIDEO_DRIVER:-dummy}" SDL_RENDER_DRIVER=software
export SDL_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT=0x0001/0x0001 RECOMP_UPDATE_RELEASES="file://$work/none.json"; echo '[]' > "$work/none.json"
shot() { # picture, keys
    "$work/app/mare-launcher" --screenshot "$work/$1" --size 1000x700 --press "$2" > "$work/$1.log" 2>&1 < /dev/null || fail "the launcher ended with $? ($1)"
}
settings="....@50,655;()........@184,455;()............"
shot 1-offered "$settings"
[ -z "${ONLY_OFFERED:-}" ] || exit 0
# (Import, then Press again: the launcher ends, and the one it starts, with no screen, does it and stays)
MARE_TRY_RESTORE=1 shot 2-pressed "$settings@${AT:-857,513};()............()............" || true
n=0; while [ -f "$mare/Backups/import.txt" ] || [ ! -f "$mare/covers/ikaruga.png" ]; do n=$((n + 1)); [ $n -lt 45 ] || fail "nothing was imported (2-pressed.png)"; sleep 1; done
sleep 1; pkill -f "^$work/app/(\./)?mare-launcher" || true
cmp -s "$old/Games/Ikaruga/settings.ini" "$mare/Games/Ikaruga/settings.ini" || fail "Ikaruga's settings did not come"
grep -q '^\[game.ikaruga\]' "$mare/launcher.ini" || fail "Ikaruga's ROM set is not known"
sums "$old" | cmp -s - "$work/before.txt" || fail "the app's own folder was changed"
ls "$mare"/Backups/*/finished.txt > /dev/null 2>&1 || fail "no backup was made"
echo "ok: imported by the button, a backup made, the app's folder as it was"
