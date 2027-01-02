#!/bin/zsh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
#
# The Typing of the Dead's word boxes (games/totd/src/word_box.cpp) change only the picture. The game plays itself into the
# first stage with them and with the arcade's (NAOMICOMP_WORD_BOXES=0):
#   - with the set's Japanese words every frame's hash (RAM, registers, cycles) and every picture is the same;
#   - with a list of plain words the same words are typed at the same frames, and the pictures are not all the same. How
#     many bytes of RAM differ at the end, and where, is printed (PROGRESS.md, The word boxes, has what they are).
#   tools/check_totd_boxes.sh ROMS [FRAMES]   (after `make GAME=totd`; ROMS: totd.zip)
ROMS=${1:?usage: tools/check_totd_boxes.sh ROMS [FRAMES]}
cd "$(dirname "$0")/.."
FRAMES=${2:-5000}
OUT=$(mktemp -d)
trap 'rm -rf $OUT' EXIT
mkdir -p $OUT/jp $OUT/own
print "words = japanese" > $OUT/jp/words.ini
print "words = own\nlist = $OUT/own/list.txt" > $OUT/own/words.ini
print -l ox ant cat jig hut fog gypsy quay pumpkin lantern "quick! (jump)" "what's that smell?" "the quick brown fox jumps over" > $OUT/own/list.txt
RECIPE=(--coin 1400 --coin 1420 --type 3150:1:ti --type 3250:1:sa --auto-type)
for f in 1600 1900 2200 2500; do RECIPE+=(--press $f:10:8000); done
for f in 1750 2050 2350 2650 2950; do RECIPE+=(--type $f:1:/); done
for words in jp own; do
    for on in 0 1; do
        o=$OUT/$words/$on
        mkdir -p $o
        SHOTS=()
        for f in $(seq 2600 50 $((FRAMES - 1))); do SHOTS+=(--shot $f:$o/$f.png); done
        NAOMICOMP_WORD_BOXES=$on build/totd/naomi-headless --game games/totd/game.cfg --roms $ROMS --player-files $OUT/$words \
            --frames $FRAMES --frame-hash --dump-ram $((FRAMES - 1)):$o/ram $RECIPE $SHOTS > $o/log 2> $o/err &
    done
done
wait
python3 -I - $OUT <<'P'
import glob, os, sys
out = sys.argv[1]
read = lambda p: open(p, 'rb').read()
ok = True
for words in ('jp', 'own'):
    a, b = f'{out}/{words}/0', f'{out}/{words}/1'
    lines = [read(d + '/log').decode().splitlines() for d in (a, b)]
    typed = [[l for l in x if l.startswith('auto-type')] for x in lines]
    hashes = [[l for l in x if l.startswith('hash')] for x in lines]
    shots = sorted(os.path.basename(p) for p in glob.glob(a + '/*.png'))
    other = [s for s in shots if read(f'{a}/{s}') != read(f'{b}/{s}')]
    same = typed[0] == typed[1] and len(typed[0]) > 3 and len(hashes[0]) == len(hashes[1]) > 0
    ram = [read(d + '/ram') for d in (a, b)]
    apart = [i for i in range(len(ram[0])) if ram[0][i] != ram[1][i]]
    if words == 'jp':
        good = same and hashes[0] == hashes[1] and not other and not apart and shots
        print(f'check_totd_boxes: Japanese: {len(hashes[0])} frames, {len(typed[0])} words, {len(shots)} pictures {"the same" if good else "DIFFERENT"}')
    else:
        good = same and other
        runs = []
        for i in apart:
            if runs and i - runs[-1][1] < 4096:
                runs[-1][1] = i
            else:
                runs.append([i, i])
        where = ', '.join(f'{0x0C000000 + x:08X}-{0x0C000000 + y:08X}' for x, y in runs[:12])
        print(f'check_totd_boxes: plain words: {len(typed[0])} words typed at {"the same" if same else "OTHER"} frames, {len(other)} of '
              f'{len(shots)} pictures with other boxes; {len(apart)} bytes of RAM apart at the end ({where})')
    ok = ok and bool(good)
sys.exit(0 if ok else 1)
P
