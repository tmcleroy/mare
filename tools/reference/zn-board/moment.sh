#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# moment.sh GAME ROMS SNAP CLOCKS OUT WORD READ...: the core from a moment of ours (moment.py says how SNAP is made) for so many clocks,
# and in OUT/out.txt when the program writes the word of RAM at WORD, and when DMA reads begin at WORD or a READ (hexadecimal, no 0x).
# After build.sh: a library another bench has built in the same folder will not do.
# Fighters' Impact's (docs/ZN.md, "Beside the whole ZN-1 core"): the list at 148930, its packet at E6B98
#   MARE_CLOCK=1700000000 mare-zn-explore --game games/ftimpact/game.cfg --roms ROMS --frames 1620 \
#       --hold system:1610:1614:16 --moment 8009bad0:914454000:snap.bin
#   moment.sh ftimpact ROMS snap.bin 112000 OUT E6B98 148930
set -e
HERE=$(cd "$(dirname "$0")"; pwd); W=${ZN_REFERENCE:-$HERE/../../../../zn-reference}; T=$(cd $HERE/../../..; pwd)
game=$1 roms=$(cd "$2"; pwd) snap=$(cd "$(dirname "$3")"; pwd)/$(basename "$3") clocks=$4 word=$6; mkdir -p "$5"; cd "$5"; shift 5
keys=$(python3 -I $HERE/memory.py $T/games/$game/game.cfg "$roms" memory.bin)
python3 -I $HERE/moment.py "$snap" memory.bin
rm -rf lib; cp -R $W/bench-board/lib . # (its own: ram.vhd is another here)
reads=false; for at in "$@"; do reads="$reads or base = 16#$at# / 4"; done
awk -v q="'" -v word="$word" -v reads="$reads" '{ print }
/data\(at mod WORDS\) := to_integer\(signed\(v\)\);/ { print "if WORDS = 2**23 and at = 16#" word "# / 4 then report \"written \" & integer" q "image(now / 12 ns) & \" \" & to_hstring(v); end if;" }
/base := to_integer\(unsigned\(address\(26 downto 2\)\)\);/ { print "if WORDS = 2**23 and dma = " q "1" q " and (" reads ") then report \"DMA reads \" & integer" q "image(now / 12 ns) & \" \" & to_hstring(address); end if;" }' $HERE/ram.vhd > ram.vhd
nvc --std=2008 -L lib --work=lib/work -a --relaxed ram.vhd lib/bench.vhd
nvc --std=2008 --ieee-warnings=off -L lib --work=lib/work -H 128m -e -gMEMORY=memory.bin -gKEYA=${keys% *} -gKEYB=${keys#* } -gCLOCKS=$clocks bench -r > out.txt 2>&1
grep -E 'written|DMA reads' out.txt
