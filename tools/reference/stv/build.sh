#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#
# The ST-V core (MiSTer-devel/Saturn_MiSTer) compiled with Verilator, bench.sv around it. The core has no licence: it is only
# run, from its own clone, and nothing of it is kept here. Usage: build.sh [core folder] (default ../stv-reference/Saturn_MiSTer
# beside this repo); the program ends up in <core>/../bench/sim, to be run from that folder.
set -e
here=$(cd "$(dirname "$0")" && pwd); core=$(cd "${1:-$here/../../../../stv-reference/Saturn_MiSTer}" && pwd); out=$core/../bench
mkdir -p "$out/rtl/Saturn/SMPC"; cd "$out"
# The ROMs inside the chips, as $readmemh reads them
sed -n 's/^ *\([0-9A-Fa-f]*\) *: *\([0-9A-Fa-f]*\);.*/@\1 \2/p' "$core/rtl/Saturn/SMPC/smpc.mif" > rtl/Saturn/SMPC/smpc.mif
cp "$core/rtl/FX68K/microrom.mem" "$core/rtl/FX68K/nanorom.mem" .
: > ' ' # (what a memory with no file asks for)
# A copy without what is only for other simulators (which names things that are gone), and one connection made twice
rm -rf core; mkdir core; cp -R "$core/rtl" core/rtl
find core/rtl -name '*.sv' -o -name '*.v' | while read -r f; do sed -i '' '/synopsys translate_off/,/synopsys translate_on/d' "$f"; done
sed -i '' '/^[[:space:]]*\.IVECF_N(),/d' core/rtl/Saturn/Saturn.sv
# The line by which one CPU signals the other (its timer's input) goes back up with a blocking assignment: on the chip the other CPU
# still sees it low at that edge, in Verilator it never does, and Radiant Silvergun waits for ever
sed -i '' 's/^\([[:space:]]*[MS]FTI\) = 1;/\1 <= 1;/' core/rtl/Saturn/DCC.sv
core=$PWD/core
files() { sed -n 's/.*qip_path) *\([^ ]*\.sv\) *\].*/\1/p' "$core/$1/$2" | sed "s#^#$core/$1/#"; }
packages=$(files rtl/SH/SH7604 SH7604.qip | grep _pkg; files rtl/Saturn Saturn.qip | grep -i _pkg | grep -v YGR)
rest=$(files rtl/SH/SH7604 SH7604.qip | grep -v _pkg; files rtl/Saturn Saturn.qip | grep -vi '_pkg\|/CD/\|/CART.sv\|RAX.sv'; files rtl/FX68K fx68k.qip)
verilator --cc --exe --build -j 5 --savable --top-module bench --Mdir obj -o ../sim -O3 --x-assign fast --x-initial fast --noassert \
    -Wno-fatal -Wno-PROCASSWIRE -Wno-lint -Wno-style -Wno-MULTIDRIVEN -Wno-BLKANDNBLK -Wno-UNOPTFLAT -Wno-COMBDLY -Wno-CASEOVERLAP -Wno-PINMISSING -Wno-LATCH -Wno-TIMESCALEMOD \
    +define+STV_BUILD=1 +define+LIGHT_SATURN=1 +define+SIM=1 -CFLAGS "-O3 -std=c++20 -include $here/save_structs.h" \
    "$here/altera.sv" $packages $rest "$core/rtl/SH_mem.sv" "$core/rtl/SH7604_mem.sv" "$here/bench.sv" "$here/main.cpp" "$here/rax_none.sv"
