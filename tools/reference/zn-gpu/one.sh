#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# one.sh NAME LOG VRAM : both sides in t-NAME, compared (KIND=board or old: with that core, build.sh)
T=$(cd "$(dirname "$0")"; pwd); B=${ZN_REFERENCE:-$T/../../../../zn-reference}/bench${KIND:+-$KIND}; D=$B/t-$1; mkdir -p $D; cd $D; rm -f out.vram
# (progressive: which lines an interlaced picture skips is another question)
python3 -c "
import sys
for l in open('$2'):
    p,w=l.split();w=int(w,16)
    if p=='1' and w>>24==8: w&=~0x20
    print(p,'%08X'%w)" > in.txt
head -c $((${#KIND} ? 2097152 : 1048576)) $3 > in.vram
s=$(date +%s); perl -e 'alarm 110; exec @ARGV' nice nvc --std=2008 -H 128m -L ../lib --work=../lib/work --ieee-warnings=off -r bench > sim.log 2>&1
../replay in.txt in.vram ours.vram $KIND; echo "== $1 $(($(date +%s)-s)) s $(grep -o 'words.*' sim.log)"; [ -f out.vram ] && python3 $T/compare.py in.vram out.vram ours.vram diff.png || tail -3 sim.log
