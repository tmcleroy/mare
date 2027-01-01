#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
# Regression check for The Typing of the Dead keyboard input on macOS/SDL:
# 1. Runs maple_keys_test (letters, digits, punctuation, Shift, Caps Lock, sub-frame taps, overlap, double-tap, Clear).
# 2. Runs the real totd binary with window-only SDL key events (--key-script, hidden window, no pad, muted) to verify:
#    - No letter/digit/mark triggers MARE shortcuts (P pause, O repeat frame-step, R rewind, 5 coin, Return JVS Start,
#      A JVS B1, Tab P2 toggle, -/= speed, Backspace/\/] practice point).
#    - Sub-frame tap (down+up in one frame) reaches the Maple keyboard.
#    - Menu open/close (Esc) isolates keyboard input (no menu-to-game leak).
#    - Caps Lock and Caps Lock + Shift produce expected Shift state.
#    - Control player 2 in the menu routes keyboard input to Player 2 (port C).
set -e
cd "$(dirname "$0")/.."
ROMS=${1:-../naomi-roms}
B=${B:-build/totd}
OUT=${OUT:-/tmp/totd-keyboard-check}

if [ ! -x "$B/maple_keys_test" ] || [ ! -x "$B/totd" ]; then
    echo "error: build maple_keys_test and totd in $B first" >&2
    exit 1
fi

"$B/maple_keys_test"

rm -rf "$OUT"
mkdir -p "$OUT/saves"

LOG="$OUT/check.log"
MARE_HOME="$OUT" \
SDL_AUDIODRIVER=dummy \
SDL_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT=0x0001/0x0001 \
SDL_MAC_BACKGROUND_APP=1 \
NAOMICOMP_HIDDEN_WINDOW=1 \
"$B/totd" \
    --roms "$ROMS/totd.zip" \
    --settings "$OUT/settings.ini" \
    --saves "$OUT/saves" \
    --unpaced \
    --features rewind \
    --key-script "frame:120;tap:p;say:AFTER_P;look;down:o;repeat:o;wait:2;say:AFTER_REPEAT_O;look;up:o;wait:2;down:r;wait:4;say:AFTER_R;look;up:r;wait:2;down:5;wait:2;say:AFTER_5;look;up:5;wait:2;down:return;wait:2;say:AFTER_RETURN;look;up:return;wait:2;down:a;wait:2;say:AFTER_A;look;up:a;wait:2;tap:tab;tap:minus;tap:equals;tap:backspace;tap:backslash;tap:rbracket;say:AFTER_EDIT_KEYS;look;say:AFTER_FAST_B;fast:b;look;wait:2;say:AFTER_FAST_B_UP;look;tap:esc;wait:2;down:a;wait:2;tap:esc;wait:2;say:AFTER_MENU_CLOSE;look;up:a;wait:2;down:caps;wait:2;up:caps;wait:2;down:a;wait:2;say:AFTER_CAPS_A;look;up:a;wait:2;down:lshift;down:a;wait:2;say:AFTER_CAPS_SHIFT_A;look;up:a;up:lshift;down:caps;wait:2;up:caps;wait:2;tap:esc;wait:2;tap:backspace;wait:2;tap:down;tap:down;tap:down;tap:down;tap:down;tap:down;tap:down;tap:down;tap:return;wait:4;down:a;wait:2;say:AFTER_P2_A;look;up:a;quit" \
    >"$LOG" 2>&1

check_after() {
    label="$1"
    pattern="$2"
    line=$(awk -v lbl="key-script: $label" '$0 == lbl { getline; print; exit }' "$LOG")
    if ! printf '%s\n' "$line" | grep -q "$pattern"; then
        echo "FAIL [$label]: expected /$pattern/, got: $line" >&2
        exit 1
    fi
}

check_after "AFTER_P" "paused=0"
check_after "AFTER_REPEAT_O" "paused=0.*p1k=00:12"
check_after "AFTER_R" "p1k=00:15"
check_after "AFTER_5" "coins=0.*p1k=00:22"
check_after "AFTER_RETURN" "p1jvs=0000.*p1k=00:28"
check_after "AFTER_A" "p1jvs=0000.*p1k=00:04"
check_after "AFTER_EDIT_KEYS" "paused=0 speed=6 p2=0"
check_after "AFTER_FAST_B" "p1k=00:05"
check_after "AFTER_FAST_B_UP" "p1k=00:00"
check_after "AFTER_MENU_CLOSE" "menu=0(closed).*p1k=00:00"
check_after "AFTER_CAPS_A" "p1k=02:04"
check_after "AFTER_CAPS_SHIFT_A" "p1k=00:04"
check_after "AFTER_P2_A" "p2=1.*p1k=00:00,00,00 p2k=00:04"

echo "check_totd_keyboard: all passed"
