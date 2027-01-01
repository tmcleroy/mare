#!/bin/zsh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
#
# Newest controls (Naomi::RefreshControls) only hands the game each reading of the controls two frames sooner. So the same
# play with it off, and with it on and every press two frames later, must be the same game: every frame's drawing the same,
# and main RAM too but for the board's last answers themselves (a few words: the two buffers the game keeps them in).
#
#   GAME=<id> PRESS="--press F:N:MASK ..." tools/check_newest_controls.sh ROMS [FRAMES]   (after `make GAME=<id>`;
#                                                             FEATURES=... and the presses to get it into play;
#                                                             SHIFT=1 for a game that gains one frame, controlsWait = 1)
GAME=${GAME:?GAME=<id>}
PRESS=${PRESS:?PRESS=\"--press F:N:MASK ...\"}
ROMS=${1:?usage: GAME=<id> PRESS=... tools/check_newest_controls.sh ROMS [FRAMES]}
FRAMES=${2:-3000}
SHIFT=${SHIFT:-2}
OUT=$(mktemp -d)
trap 'rm -rf $OUT' EXIT
for on in 0 1; do
    presses=()
    for p in ${=PRESS}; do
        [[ $p == --press ]] && continue
        presses+=(--press $((${p%%:*} + SHIFT * on)):${p#*:})
    done
    build/$GAME/naomi-headless --game games/$GAME/game.cfg --roms $ROMS --features ${FEATURES:-free_play},newest_controls=$on $presses \
        --render-digests $OUT/drawn$on --dump-ram $((FRAMES - 10)):$OUT/ram$on --frames $FRAMES > $OUT/log$on 2>&1 &
done
wait
python3 -I - $OUT $GAME <<'P'
import array, sys
out, game = sys.argv[1:3]
a, b = (open(f'{out}/drawn{n}').read().splitlines() for n in (0, 1))
apart = [i for i, (x, y) in enumerate(zip(a, b)) if x != y]
m, n = (array.array('I', open(f'{out}/ram{k}', 'rb').read()) for k in (0, 1))
words = [i * 4 for i in range(len(m)) if m[i] != n[i]] if m != n else []
print(f'{game}: newest controls: {len(a)} and {len(b)} pictures drawn, {len(set(a))} of them different; {len(apart)} not the same '
      f'{[a[i][:40] for i in apart[:3]]}; words of RAM apart: {len(words)} {[hex(0x0C000000 + w) for w in words[:8]]}')
sys.exit(0 if a and len(a) == len(b) and not apart and len(words) <= 8 else 1)
P
