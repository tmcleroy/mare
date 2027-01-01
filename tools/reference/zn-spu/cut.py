# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# cut.py LOG SAMPLES OUT : a log from play without the silence before its first key on (nothing plays before it on either side)
import sys
lines = open(sys.argv[1]).read().split('\n')[:-1]
key = next((i for i, l in enumerate(lines) if l.split()[0] == '1' and l.split()[1] in ('392', '394') and l.split()[2] != '0'), 0)
lines = [l for l in lines[:key] if l != '0 0 0'] + lines[key:]
n = 0
for i, l in enumerate(lines):
    n += l == '0 0 0'
    if n > int(sys.argv[2]): lines = lines[:i]; break
open(sys.argv[3], 'w').write('\n'.join(lines) + '\n')
