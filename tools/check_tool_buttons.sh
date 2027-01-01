#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# The two steps that took Rewind from every game (2026-12-29, "Rewind doesn't work in Soulcalibur"), end to end:
#  1. in SF EX Plus, Set up buttons gives the left trigger (Rewind's) to Heavy punch, then the game is closed;
#  2. the launcher takes what the game left as the collection's layout, into every other game's settings.ini.
# Rival Schools' and a NAOMI game's (Marvel vs. Capcom 2) must keep Rewind on the left trigger, and the practice point
# and Fast forward on their shoulders. The launcher is a copy beside a stand-in SF EX Plus that runs the real one with
# --setup-test (frontend/main.cpp), and is driven by --screenshot --press: Play on the chosen game's panel (pick=sfexp; at 1280x800, so moved when that panel is).
# Usage: tools/check_tool_buttons.sh BUILD ZN_ROMS NAOMI_ROMS   (as make check-tool-flow)
set -eu
B=$(cd "${1:-build}" && pwd); ZN=$(cd "${2:-../zn-roms}" && pwd); NAOMI=$(cd "${3:-../naomi-roms}" && pwd)
T=$(mktemp -d "${TMPDIR:-/tmp}/mare-tools.XXXXXX")
trap '[ "${fail:-1}" = 0 ] && rm -rf "${T:?}"' EXIT # (kept when it fails, to look at)
mkdir -p "$T/home" "$T/bin"
cp "$B/mare-launcher" "$T/bin/"
ln -s "$B/rvschool" "$T/bin/rvschool"
# (a NAOMI game is in the list when its program is beside the launcher: one that does nothing, as only its settings.ini
# is looked at, which the launcher writes from the game's own table)
printf '#!/bin/sh\nexit 0\n' > "$T/bin/mvsc2"
chmod +x "$T/bin/mvsc2"
# (the gamepad, in Set up buttons' order: A to begin, the d-pad tried, then the six buttons (X, Y, the left trigger;
# A, B, the right trigger), Start and Coin, and Start to keep them)
EV='ba,bdpup,bdpdown,bdpleft,bdpright,bx,by,tlefttrigger,ba,bb,trighttrigger,bstart,bback,bstart'
cat > "$T/bin/sfexp" <<EOF
#!/bin/sh
exec "$B/sfexp" "\$@" --frames 100 --shot "60:$T/shown.png" --setup-test "60:$EV:$T/setup"
EOF
chmod +x "$T/bin/sfexp"
cat > "$T/home/launcher.ini" <<EOF
[game.sfexp]
rom=$ZN/sfexp.zip
[game.rvschool]
rom=$ZN/rvschool.zip
[game.mvsc2]
rom=$NAOMI/mvsc2.zip
[mare]
background=off
pick=sfexp
[launcher]
preset_chosen.sfexp=1
preset_chosen.rvschool=1
preset_chosen.mvsc2=1
EOF
DOTS=$(printf '.%.0s' $(seq 1500)) WAIT=$(printf '.%.0s' $(seq 60)) # (the panel settled first; then the game's time)
MARE_HOME="$T/home" SDL_AUDIO_DRIVER=dummy MARE_HIDDEN_WINDOW=1 timeout 300 "$T/bin/mare-launcher" \
    --screenshot "$T/after" --size 1280x800 --press "$WAIT@1042,517;()$DOTS" > "$T/launcher.log" 2>&1 || true
pad() { # (a game's [gamepad1] value, or "" when not written)
    awk -v k="$2" '/^\[gamepad1\]/{s=1;next} /^\[/{s=0} s && index($0, k"=")==1 {sub(/^[^=]*=/,""); print}' "$T/home/$1/settings.ini" 2>/dev/null || true
}
fail=0
is() { # game action wanted
    got=$(pad "$1" "$2")
    if [ "$got" != "$3" ]; then echo "FAILED: $1: $2 is \"$got\", not \"$3\""; fail=1; fi
}
is sfexp b3 lefttrigger # (step 1 happened: Heavy punch has the left trigger)
if [ "$(pad sfexp b3)" != lefttrigger ]; then
    echo "FAILED: SF EX Plus's Set up buttons didn't run (the launcher's Play missed?): $T"; tail -5 "$T/launcher.log"
    exit 1
fi
for g in rvschool mvsc2; do
    is $g rewind lefttrigger
    is $g point_back leftshoulder
done
is rvschool point_set rightshoulder
is rvschool fast_forward righttrigger
[ $fail = 0 ] && echo "tool buttons through the launcher: Rewind kept in Rival Schools and Marvel vs. Capcom 2"
exit $fail
