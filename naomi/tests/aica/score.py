# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
# score.py CAIQUE RESULTS [CASE...]: what a run of caique's cases (tests/aica/run.sh) wrote, beside what the Dreamcast
# wrote (caique-rtl's tests/<case>/hw9). Per case: each capture (.hdr/.bin) compared with caique's cap_cmp (aligned at
# its first sound: streams the same in every sample), each text file line by line. A line per case, then the totals.
import os
import subprocess
import sys

caique, results = sys.argv[1], sys.argv[2]
tests = os.path.join(caique, 'model', 'tests')
cap_cmp = os.path.join(caique, 'model', 'build', 'tools', 'cap_cmp')
cases = sys.argv[3:] or sorted(c for c in os.listdir(tests) if os.path.isdir(os.path.join(tests, c, 'hw9')))
skip = {'console.log', 'replay_fit.txt', 'replay_log.txt', 'replay.txt', 'status'}
total = {'streams': 0, 'same': 0, 'lines': 0, 'linesame': 0, 'missing': 0}
for case in cases:
    hw = os.path.join(tests, case, 'hw9')
    ours = os.path.join(results, case)
    if not os.path.isdir(hw):
        continue
    streams = same = lines = linesame = missing = 0
    for name in sorted(os.listdir(hw)):
        if name in skip or name.startswith('replay.'):
            continue
        base, ext = os.path.splitext(name)
        if ext == '.bin' and os.path.exists(os.path.join(hw, base + '.hdr')):
            continue
        if ext == '.hdr':
            if not os.path.exists(os.path.join(ours, name)):
                missing += 1
                continue
            out = subprocess.run([cap_cmp, os.path.join(hw, base), os.path.join(ours, base)], capture_output=True, text=True).stdout
            for line in out.splitlines():
                line = line.strip()
                if line.startswith('stream '):
                    streams += 1
                    a, b = line.split(':')[1].split()[0].split('/')
                    same += a == '0' and b != '0'
            if 'stream ' not in out:
                missing += 1
        elif ext in ('.txt', '') or name.endswith('.log'):
            p = os.path.join(ours, name)
            if not os.path.exists(p):
                missing += 1
                continue
            a = open(os.path.join(hw, name), errors='replace').read().splitlines()
            b = open(p, errors='replace').read().splitlines()
            lines += max(len(a), len(b))
            linesame += sum(x == y for x, y in zip(a, b))
    print(f'{case:20} captures: {same}/{streams} streams the same  text: {linesame}/{lines} lines the same  missing {missing}')
    for k, v in (('streams', streams), ('same', same), ('lines', lines), ('linesame', linesame), ('missing', missing)):
        total[k] += v
print(f"ALL: {total['same']}/{total['streams']} capture streams the same in every sample, "
      f"{total['linesame']}/{total['lines']} text lines the same, {total['missing']} files missing")
