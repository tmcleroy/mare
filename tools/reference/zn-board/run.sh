#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# run.sh GAME ROMS CLOCKS OUT: the core from its power-up for so many clocks of 33.8688 MHz, and what its program did to the board
# in OUT/bus.txt (log.vhd). About 12,000 clocks a second.
set -e
HERE=$(cd "$(dirname "$0")"; pwd); W=${ZN_REFERENCE:-$HERE/../../../../zn-reference}; T=$(cd $HERE/../../..; pwd)
game=$1 roms=$(cd "$2"; pwd) clocks=$3; mkdir -p "$4"; cd "$4"
keys=$(python3 -I $HERE/memory.py $T/games/$game/game.cfg "$roms" memory.bin)
L=$W/bench-board/lib
nvc --std=2008 --ieee-warnings=off -L $L --work=$L/work -H 128m -e -gMEMORY=memory.bin -gKEYA=${keys% *} -gKEYB=${keys#* } -gCLOCKS=$clocks bench -r
