#!/bin/zsh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of naomicomp; as neogecomp's tools/check_one_frame_less.sh.
#
# One frame less (port/gpu_render.cpp, ShownBuffer) only shows each picture a frame sooner. The same play (random after the
# coins and Start) with it off and on: every picture shown with it must be the next one shown without it, pixel for pixel,
# and the game's memory at the end the same. A picture the game draws while it slows down is shown for as many frames as
# without it, so a few there may come more than a frame sooner: those are counted apart, and must still be the board's own.
# FEATURE=draw_at_once checks Draw at once (port/main.cpp, drawAhead) the same way: its pictures are two frames sooner.
#
#   GAME=<id> tools/check_one_frame_less.sh ROMS [FRAMES]   (after `make GAME=<id>`; FROM=1500: the first frame compared;
#                                                             PRESS="--press F:N:MASK ..." and FEATURES=... to get it into play)
GAME=${GAME:?GAME=<id>}
ROMS=${1:?usage: GAME=<id> tools/check_one_frame_less.sh ROMS [FRAMES]}
FRAMES=${2:-3000}
FROM=${FROM:-1500}
FEATURE=${FEATURE:-one_frame_less}
OUT=$(mktemp -d)
trap 'rm -rf $OUT' EXIT
for on in 0 1; do
    # (KEEP_CHOICES: two copies at once are slow, and Draw at once would give way to One frame less part of the way)
    NAOMICOMP_KEEP_CHOICES=1 NAOMICOMP_HIDDEN_WINDOW=1 NAOMICOMP_SHOWN_LOG=$OUT/shown$on build/$GAME/$GAME --game games/$GAME/game.cfg --roms $ROMS --mute \
        --settings $OUT/$on.ini --saves $OUT/saves$on --features ${FEATURES:-free_play},$FEATURE=$on ${=PRESS} \
        --dump-ram $((FRAMES - 10)):$OUT/ram$on --frames $FRAMES > $OUT/log$on 2>&1 &
done
wait
python3 -I - $OUT $GAME $FROM $FEATURE <<'P'
import sys
out, game, start, feature = sys.argv[1], sys.argv[2], int(sys.argv[3]), sys.argv[4]
by = 2 if feature == 'draw_at_once' else 1
def read(n):
    d = {}
    for l in open(f'{out}/shown{n}'):
        f = l.split()
        d[int(f[0])] = (f[5], int(f[1]), f[2])
    return d
off, on = read(0), read(1)
frames = [f for f in sorted(on) if f >= start and f + by + 2 in off]
next_ = sum(on[f][0] == off[f + by][0] for f in frames)
same = sum(off[f][0] == off[f + by][0] for f in frames)
sooner = [f for f in frames if on[f][0] != off[f + by][0] and on[f][0] in (off[f + by + 1][0], off[f + by + 2][0])]
later = [f for f in frames if by > 1 and on[f][0] != off[f + by][0] and f not in sooner and on[f][0] in (off[f + 1][0], off[f][0])]
wrong = [f for f in frames if on[f][0] != off[f + by][0] and f not in sooner and f not in later]
ram = open(f'{out}/ram0', 'rb').read() == open(f'{out}/ram1', 'rb').read()
print(f'{game}: {feature}: {next_} of {len(frames)} pictures are {by} sooner ({same} stood still), {len(sooner)} sooner still, '
      f'{len(later)} less soon {later[:8]}, {len(wrong)} wrong {wrong[:8]}; memory {"the same" if ram else "DIFFERS"}')
sys.exit(0 if frames and not wrong and ram else 1)
P
