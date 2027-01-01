#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# The whole ZN-1 core compiled for nvc (brew install nvc), with memories around it (ram.vhd) and a log of what its program writes
# to and reads from the board. The core is not ours and not in this repository: its folder is ZN1_MiSTer in $ZN_REFERENCE. Then run.sh
set -e
HERE=$(cd "$(dirname "$0")"; pwd); W=${ZN_REFERENCE:-$HERE/../../../../zn-reference}; mkdir -p $W/bench-board; cd $W/bench-board
S=../PSX_MiSTer/sim/system/src/mem; R=../ZN1_MiSTer/source/rtl
n() { nvc --std=2008 -L lib "$@"; }
rm -rf lib; mkdir lib lib/src
n --work=lib/altera_mf -a $HERE/altera.vhd
n --work=lib/mem -a --relaxed $S/dpram.vhd $S/RamMLAB.vhd $S/SyncFifo.vhd $S/SyncRamDualByteEnable.vhd $R/SyncFifoFallThrough.vhd $R/SyncFifoFallThroughMLAB.vhd $R/SyncRam.vhd $R/SyncRamDual.vhd
for f in $(sed -n 's/.*(qip_path) \([A-Za-z0-9_]*\.vhd\).*/\1/p' $R/psx.qip | grep -v -i -E '^(dpram|RamMLAB|cd_top|psx_top|psx_mister|zn1_io|zn_sio)\.vhd$') cat702.vhd znmcu.vhd zn1_io.vhd zn_sio.vhd psx_top.vhd psx_mister.vhd; do
    g=$(ls $R | grep -i "^$f\$" | head -1); cp $R/$g lib/src/$f
done
cd lib/src
grep -l 'altera_mf' *.vhd | grep -v -E 'memorymux|zn1_io' | xargs sed -i.bak '/altera_mf/Id'
sed -i.bak 's/, *rdw_mixed => "OLD_DATA"//' datacache.vhd
sed -i.bak '/goutput : if/s/1 = 1/false/' spu.vhd
sed -i.bak "s/gexport : if is_simu = '1'/gexport : if false/" psx_top.vhd
sed -i.bak -E 's/^( *Gun[12][XY] <= ).*/\1x"80";/' psx_top.vhd # (the light guns' aim: before the first clock it is out of range)
awk -v from="$HERE/log.vhd" '/^end architecture/ { while ((getline line < from) > 0) print line } { print }' psx_top.vhd > t && mv t psx_top.vhd
sed -i.bak -E 's/to_unsigned\((.*(- vDisplayStart|lineMax - ).*), 9\)/resize(unsigned(to_signed(\1, 12)), 9)/' gpu_videoout_async.vhd gpu_videoout_sync.vhd # (below 0 it wraps, as in the chip)
# nvc holds the parts of a two-way port nobody drives at 'U': the dividers' answers are released by the two that only read them
for f in gpu_poly gpu_line; do
    awk '{ print } /^begin/ && !d { d = 1; for (i = 1; i <= 6; i++) printf "div%d.done <= '"'Z'"'; div%d.quotient <= (others => '"'Z'"'); div%d.remainder <= (others => '"'Z'"');\n", i, i, i }' $f.vhd | sed 's/> drawingAreaRight) then/> to_integer(drawingAreaRight)) then/' > t && mv t $f.vhd
done
cd ../..
F=$(sed -n 's/.*(qip_path) \([A-Za-z0-9_]*\.vhd\).*/\1/p' $R/psx.qip | grep -v -i -E '^(dpram|RamMLAB|cd_top|psx_top|psx_mister|zn1_io|zn_sio)\.vhd$')
n --work=lib/psx -a --relaxed $S/dpram.vhd $S/RamMLAB.vhd $(for f in $F cat702.vhd znmcu.vhd zn1_io.vhd zn_sio.vhd psx_top.vhd psx_mister.vhd; do echo lib/src/$f; done)
python3 -I $HERE/bench.py $R lib/bench.vhd
n --work=lib/work -a --relaxed $HERE/ram.vhd lib/bench.vhd
echo built
