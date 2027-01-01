#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# music.py OURS.wav RECORDING [FROM SECONDS] : does the music run as fast as in a recording, and is it as high? Needs numpy and ffmpeg.
# OURS is from `<id>-headless --wav`; FROM and SECONDS pick the part of the recording with the game in it (look at its picture:
# music of another game can match a little). 6-second pieces of ours, 2 s apart, are looked for in the recording by where the notes
# begin, at our tempo and at that of a timer that counts one tick more (2.2 % slower). Pieces that follow each other in both give
# the tempo; the notes' frequencies in them give the pitch. `next` is the best fit elsewhere: music that repeats has it close.
import subprocess
import sys

import numpy as np

RATE, HOP = 22050, 110 # 5 ms a step
SLOWER = 1 / 1.0227 # (257 - 212 ticks for 256 - 212)


def load(path, cut=()):
    at = ['-ss', cut[0], '-t', cut[1]] if cut else []
    run = subprocess.run(['ffmpeg', '-v', 'error', *at, '-i', path, '-ac', '1', '-ar', str(RATE), '-f', 'f32le', '-'], stdout=subprocess.PIPE)
    return np.frombuffer(run.stdout, np.float32)


# How much louder each of 16 bands gets, step by step
def onsets(x):
    n, window = (len(x) - 1024) // HOP, np.hanning(1024).astype(np.float32)
    out, edges = np.zeros((n, 16), np.float32), np.unique(np.geomspace(3, 500, 17).astype(int))
    for a in range(0, n, 2000):
        k = np.arange(a, min(n, a + 2000))
        m = np.abs(np.fft.rfft(x[k[:, None] * HOP + np.arange(1024)] * window, axis=1))
        for b in range(len(edges) - 1):
            out[k, b] = np.log1p(20 * m[:, edges[b]:edges[b + 1]].mean(1))
    d = np.maximum(0, out[4:] - out[:-4])
    return d - d.mean(0)


def fits(a, b):
    n, size = len(a), 1
    while size < len(b) + n:
        size *= 2
    c = np.fft.irfft((np.fft.rfft(b, size, axis=0) * np.conj(np.fft.rfft(a, size, axis=0))).sum(1), size)[:len(b) - n]
    e = np.concatenate([[0], np.cumsum((b * b).sum(1))])
    return c / np.sqrt((a * a).sum() * (e[n:n + len(c)] - e[:len(c)]) + 1e-9)


# As it would be, played `speed` times as fast
def played(a, speed):
    t = np.arange(int(len(a) / speed)) * speed
    i = np.minimum(t.astype(int), len(a) - 2)
    f = (t - i)[:, None]
    return a[i] * (1 - f) + a[i + 1] * f


ours, theirs = load(sys.argv[1]), load(sys.argv[2], sys.argv[3:5])
a, b = onsets(ours), onsets(theirs)
size, places, slower = int(6 * RATE / HOP), [], []
for at in range(0, len(a) - size, size // 3):
    piece = a[at:at + size]
    if (piece * piece).sum() < 1:
        continue
    c = fits(piece, b)
    k = int(c.argmax())
    part = .5 * (c[k - 1] - c[k + 1]) / (c[k - 1] - 2 * c[k] + c[k + 1]) if 0 < k < len(c) - 1 else 0
    slow, other = fits(played(piece, SLOWER), b).max(), np.concatenate([c[:max(0, k - 20)], c[k + 20:]]).max()
    places.append((at * HOP / RATE, (k + part) * HOP / RATE, c[k], slow))
    print(f'ours {places[-1][0]:6.1f} s: at {places[-1][1]:7.2f} s, fit {c[k]:.2f} (next {other:.2f}); 2.2 % slower {slow:.2f}')
runs = []
for p in places: # (pieces that keep their distance; one that jumped to a repeat in between does not end a run)
    run = next((r for r in runs if abs((p[1] - r[-1][1]) - (p[0] - r[-1][0])) < .04 and p[2] > .12), None)
    run.append(p) if run else runs.append([p])
for r in sorted((r for r in runs if len(r) >= 4), key=lambda r: r[0][0]):
    t, u = np.array([p[0] for p in r]), np.array([p[1] for p in r])
    line = np.polyfit(t, u, 1)
    print(f'ours {t[0]:.0f} to {t[-1] + 6:.0f} s, {len(r)} pieces: the recording takes {100 * (line[0] - 1):+.2f} % longer '
          f'(scatter {1000 * np.std(u - np.polyval(line, t)):.1f} ms); fit {np.mean([p[2] for p in r]):.2f}, 2.2 % slower {np.mean([p[3] for p in r]):.2f}')
scale = np.geomspace(300, 6000, 60000)
step, total = np.log(scale[1] / scale[0]), np.zeros(801)
for t, u, fit, _ in places:
    n = 6 * RATE
    pair = [x[int(s * RATE):int(s * RATE) + n] for x, s in ((ours, t), (theirs, u))]
    if fit < .12 or min(map(len, pair)) < n:
        continue
    pair = [np.interp(scale, np.fft.rfftfreq(2 * n, 1 / RATE), np.log1p(np.abs(np.fft.rfft(p * np.hanning(n), 2 * n)))) for p in pair]
    pair = [p - np.convolve(p, np.ones(400) / 400, 'same') for p in pair]
    total += [(pair[0][1000:-1000] * pair[1][1000 + k:len(scale) - 1000 + k]).sum() for k in range(-400, 401)]
print(f'the recording is {100 * (np.exp((int(total.argmax()) - 400) * step) - 1):+.2f} % higher')
