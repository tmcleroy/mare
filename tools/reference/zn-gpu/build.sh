#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# The PlayStation core's GPU, compiled for nvc (brew install nvc) with bench.vhd around it. The core is not ours and not in
# this repository: git clone https://github.com/MiSTer-devel/PSX_MiSTer into $ZN_REFERENCE (compared: a6da93c).
# build.sh board, build.sh old: the same made into an arcade board's, with 2 MB, by SYSTEM11_MiSTer (clone
# https://github.com/misteraddons/SYSTEM11_MiSTer; compared: c2f2374), as the usual chip or System 11's older one. Each has a
# folder of its own; then one.sh with KIND=board or KIND=old.
# Then: mare-zn-headless ... --gpu-log FRAME:COUNT:/tmp/x, one.sh NAME /tmp/x.txt /tmp/x.vram; or random_log.py for a log.
set -e
HERE=$(cd "$(dirname "$0")"; pwd); W=${ZN_REFERENCE:-$HERE/../../../../zn-reference}; B=$W/bench; P=../PSX_MiSTer; S=$P/sim/system/src/mem; R=$P/rtl
[ "$1" ] && { B=$W/bench-$1; R=../SYSTEM11_MiSTer/source/rtl; }
mkdir -p $B; cd $B
n() { nvc --std=2008 -L lib "$@"; }
rm -rf lib; mkdir lib
n --work=lib/mem -a --relaxed $S/dpram.vhd $S/RamMLAB.vhd $S/SyncFifo.vhd $S/SyncRamDualByteEnable.vhd $R/SyncFifoFallThrough.vhd $R/SyncFifoFallThroughMLAB.vhd $R/SyncRam.vhd $R/SyncRamDual.vhd
F="$S/dpram.vhd"; for f in divider pGPU mul32u mul9s gpu_fillVram gpu_cpu2vram gpu_vram2vram gpu_vram2cpu gpu_line gpu_rect gpu_poly gpu_pixelpipeline gpu; do F="$F $R/$f.vhd"; done
# The picture output isn't needed for drawing (and trips range checks): its interface, with nothing behind it
{ sed '/^end entity/q' $R/gpu_videoout.vhd; cat <<'S'
architecture stub of gpu_videoout is
begin
   allowunpause <= '1'; Gun1IRQ10 <= '0'; Gun2IRQ10 <= '0';
   videoout_reports <= (others => '0');
   requestVRAMEnable <= '0'; requestVRAMMirror <= '0';
   requestVRAMXPos <= (others => '0'); requestVRAMYPos <= (others => '0'); requestVRAMSize <= (others => '0');
end architecture;
S
} > lib/videoout_stub.vhd
F=$(echo "$F" | sed "s# $R/gpu.vhd# lib/videoout_stub.vhd $R/gpu.vhd#")
# nvc holds the parts of a two-way port nobody drives at 'U': the dividers' answers are released by the two that only read them
for f in gpu_line gpu_poly; do
    awk '{ print } /^begin/ && !d { d = 1; for (i = 1; i <= 6; i++) printf "div%d.done <= '"'Z'"'; div%d.quotient <= (others => '"'Z'"'); div%d.remainder <= (others => '"'Z'"');\n", i, i, i }' $R/$f.vhd | sed 's/> drawingAreaRight) then/> to_integer(drawingAreaRight)) then/' > lib/$f.vhd # (a number below 0 beside an unsigned one stops nvc)
    F=$(echo "$F" | sed "s# $R/$f.vhd# lib/$f.vhd#")
done
n --work=lib/psx -a --relaxed $F
if [ "$1" ]; then
    sed -e "s/      clk1x => clk1x, clk2x/      gpuType1 => '$([ "$1" = old ] && echo 1 || echo 0)', &/" -e 's/262143/524287/; s/262144/524288/g; s/vaddr(19 downto 3)/vaddr(20 downto 3)/' $HERE/bench.vhd > lib/bench.vhd
else
    cp $HERE/bench.vhd lib/bench.vhd
fi
n --work=lib/work -a --relaxed lib/bench.vhd
nvc --std=2008 -L lib --work=lib/work -e bench 2>&1
c++ -std=c++20 -O2 $HERE/replay.cpp $HERE/../../../boards/zn/gpu.cpp $HERE/../../../boards/zn/sharp.cpp -o replay
