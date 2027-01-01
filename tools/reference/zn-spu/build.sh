#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# The ZN-1 core's sound unit, compiled for nvc (brew install nvc) with bench.vhd around it, and replay beside it. The core is not
# ours and not in this repository: its folder is ZN1_MiSTer in $ZN_REFERENCE (PSX_MiSTer's, before a filter was put on its reverb).
# Then: mare-zn-headless ... --sound-log FRAME:COUNT:/tmp/x and one.sh NAME /tmp/x.txt /tmp/x.ram
set -e
HERE=$(cd "$(dirname "$0")"; pwd); W=${ZN_REFERENCE:-$HERE/../../../../zn-reference}; mkdir -p $W/bench-spu; cd $W/bench-spu
S=../PSX_MiSTer/sim/system/src/mem; R=${ZN_SPU_CORE:-../ZN1_MiSTer/source/rtl}; F=../PSX_MiSTer/rtl
n() { nvc --std=2008 -L lib "$@"; }
rm -rf lib; mkdir lib
n --work=lib/mem -a --relaxed $S/dpram.vhd $S/RamMLAB.vhd $S/SyncFifo.vhd $S/SyncRamDualByteEnable.vhd $F/SyncFifoFallThrough.vhd $F/SyncFifoFallThroughMLAB.vhd $F/SyncRam.vhd $F/SyncRamDual.vhd
# The next sample waits while the log's writes are made, and the core's own debugging log is left out
sed 's/sampleticks < 767/sampleticks < 762 or cpuPaused = '"'1'"'/; s/sampleticks <= sampleticks + 1/if cpuPaused = '"'0'"' or sampleticks < 750 then sampleticks <= sampleticks + 1; end if/; /goutput : if/s/1 = 1/false/' $R/spu.vhd > lib/spu.vhd
sed '/altera_mf/Id' $R/spu_ram.vhd > lib/spu_ram.vhd # (named there, not used)
n --work=lib/psx -a --relaxed $S/dpram.vhd $R/spu_gauss.vhd lib/spu_ram.vhd lib/spu.vhd
n --work=lib/work -a --relaxed $HERE/bench.vhd
nvc --std=2008 -L lib --work=lib/work -e bench 2>&1
c++ -std=c++20 -O2 $HERE/replay.cpp $HERE/../../../boards/zn/spu.cpp -o replay
c++ -std=c++20 -O2 -DZN_SPU_AS_CORE $HERE/replay.cpp $HERE/../../../boards/zn/spu.cpp -o replay-as-core
