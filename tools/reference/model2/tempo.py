#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""Virtua Fighter 2's sound here beside a capture of a real board (docs/MODEL2.md, "The sound beside real boards"). Needs numpy and ffmpeg.
The recordings are not kept here: fetch them.
  vf2-headless ... --frames 17000 --no-picture --wav ours.wav
  tempo.py ours.wav CAPTURE --from SECONDS --to SECONDS --later SECONDS      (of ours; the capture's time less ours, right within 0.8)
Says how much later the capture's music comes with each second (0: the same tempo), found as the straight line along which the waveforms agree
best; then each band's level against the capture's, and how well its rise and fall goes together."""
import argparse
import subprocess

import numpy as np
from numpy.fft import irfft, rfft

ap = argparse.ArgumentParser()
ap.add_argument('ours'); ap.add_argument('capture')
ap.add_argument('--from', dest='start', type=float, required=True); ap.add_argument('--to', type=float, required=True); ap.add_argument('--later', type=float, required=True)
a = ap.parse_args()
R, HALF, NEAR = 44100, 22050, int(.9 * 44100)
BANDS = [(30, 120), (120, 300), (300, 800), (800, 2000), (2000, 5000), (5000, 9000), (9000, 14000)]


def sound(path):
    raw = subprocess.run(['ffmpeg', '-v', 'error', '-i', path, '-ac', '1', '-ar', str(R), '-f', 'f32le', '-'], capture_output=True, check=True).stdout
    return np.frombuffer(raw, np.float32)


x, y = sound(a.ours), sound(a.capture)
times = np.arange(a.start, a.to, .5)
rows, here, there = [], [], []
f = np.fft.rfftfreq(HALF, 1 / R)
power = lambda v: [float((np.abs(rfft(v * np.hanning(HALF))) ** 2)[(f >= l) & (f < u)].sum()) + 1e-9 for l, u in BANDS]
for t in times:
    i, j = int(t * R), int((t + a.later) * R)
    p, q = x[i:i + HALF], y[j - NEAR:j + HALF + NEAR]
    c = irfft(rfft(q, 1 << 17) * np.conj(rfft(p, 1 << 17)), 1 << 17)[:2 * NEAR]
    s = np.concatenate([[0], np.cumsum(q.astype(float) ** 2)])
    c = np.abs(c / (np.sqrt(s[HALF:HALF + 2 * NEAR] - s[:2 * NEAR]) * np.sqrt((p.astype(float) ** 2).sum()) + 1e-3))
    c = c[:len(c) // 44 * 44].reshape(-1, 44).max(1)  # (the best of each millisecond)
    rows.append(c - np.median(c))
    here.append(power(p)); there.append(power(y[j:j + HALF]))
rows = np.array(rows)
near = np.maximum(np.maximum(rows[:, :-2], rows[:, 1:-1]), rows[:, 2:])
found = []
for slope in np.arange(-25, 25.01, .25):
    total = np.zeros(near.shape[1])
    for row, t in zip(near, times - a.start):
        at = np.arange(near.shape[1]) + int(round(slope * t))
        ok = (at >= 0) & (at < near.shape[1])
        total[ok] += row[at[ok]]
    total = total[100:-100] / len(near)
    found.append((total.max(), slope, int(total.argmax()) + 101 - 900))
print('the capture later by (ms a second: how alike, from):', '  '.join(f'{s:+.2f}: {v:.3f}, {z:+d} ms' for v, s, z in sorted(found, reverse=True)[:4]))
here, there = 10 * np.log10(here), 10 * np.log10(there)
for n, (l, u) in enumerate(BANDS):
    print(f'{l:6}-{u:<6} Hz: ours {np.median(here[:, n] - there[:, n]):+.1f} dB, going together {np.corrcoef(here[:, n], there[:, n])[0, 1]:.2f}')
