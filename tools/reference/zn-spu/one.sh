#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# one.sh NAME LOG RAM : both sides in t-NAME, compared sample by sample
T=$(cd "$(dirname "$0")"; pwd); B=${ZN_REFERENCE:-$T/../../../../zn-reference}/bench-spu; D=$B/t-$1; mkdir -p $D; cd $D; rm -f out.txt
cp $2 in.txt; cp $3 in.ram; s=$(date +%s)
nice nvc --std=2008 -L ../lib --work=../lib/work --ieee-warnings=off -r bench > sim.log 2>&1
{ echo "== $1 $(($(date +%s)-s)) s $(grep -o 'samples.*' sim.log)"
[ -s out.txt ] || tail -3 sim.log
for r in replay-as-core replay; do ../$r in.txt in.ram $r.txt; python3 $T/compare.py out.txt $r.txt $r; done; } > result.txt; cat result.txt
