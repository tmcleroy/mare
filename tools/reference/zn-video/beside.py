#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""Our board beside a clean capture of a real one, by likeness alone (docs/ZN.md, "System 12 beside footage of a real board"): for each
moment of the video, which of our frames looks most like it, and how far apart the two counts are. The same number all the way is the same
speed. Needs numpy, ffmpeg and the probe (cmake --build build --target mare-zn-probe). The video is not kept here: fetch it yourself.
  beside.py GAME VIDEO --from SECONDS --for SECONDS --ours FIRST:LAST [--crop W:H:X:Y] [--top LINES] [--every FRAMES]
--crop cuts the game's picture out of the video; --rate is how many of the board's
pictures a second of the video holds (59.817 for one timed by a clock, 60 or so for one that took a picture for each of the board's);
--top is how many lines at the top of ours the capture does not have. For Tekken 3:
  beside.py tekken3 gS2ozrukDP8.mp4 --from 15 --for 59 --ours 2990:7100 --crop 476:360:82:0 --top 12"""
import argparse
import os
import subprocess
import sys

import numpy as np

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'probe'))
from probe import Probe  # noqa: E402

W, H = 48, 36


def small(a):
    ys, xs = (np.linspace(0, n, m + 1).astype(int) for n, m in ((a.shape[0], H), (a.shape[1], W)))
    s = np.add.reduceat(np.add.reduceat(a.astype(np.float32), ys[:-1], 0), xs[:-1], 1)
    return s / (np.diff(ys)[:, None, None] * np.diff(xs)[None, :, None])


def alike(a):  # (without the lowest lines, where the credits are; brightness and contrast taken out)
    a = np.asarray(a, np.float32)[:, :32].reshape(len(a), -1)
    a = a - a.mean(1, keepdims=True)
    return a / (np.linalg.norm(a, axis=1, keepdims=True) + 200)


ap = argparse.ArgumentParser()
ap.add_argument('game'); ap.add_argument('video')
ap.add_argument('--from', dest='start', type=float, default=0); ap.add_argument('--for', dest='length', type=float, default=60)
ap.add_argument('--ours', required=True); ap.add_argument('--crop'); ap.add_argument('--top', type=int, default=0)
ap.add_argument('--every', type=int, default=30); ap.add_argument('--rate', type=float, default=60)
a = ap.parse_args()
first, last = map(int, a.ours.split(':'))
p = Probe(a.game)
p.run(first)
ours = []
for _ in range(first, last):
    p.run(1)
    picture = p.picture()[..., :3]
    ours.append(small(picture[picture.shape[0] * a.top // 240:]))
cut = 'crop=%s,' % a.crop if a.crop else ''
raw = subprocess.run(['ffmpeg', '-v', 'error', '-ss', str(a.start), '-t', str(a.length), '-i', a.video, '-vf', '%sscale=%d:%d:flags=area' % (cut, W, H),
                      '-r', str(a.rate), '-f', 'rawvideo', '-pix_fmt', 'rgb24', '-'], capture_output=True, check=True).stdout
video = np.frombuffer(raw, np.uint8).reshape(-1, H, W, 3)[::a.every]
with np.errstate(all='ignore'):
    s = alike(video) @ alike(ours).T
best = s.argmax(1)
at = np.arange(len(video)) * a.every + round(a.start * a.rate)
apart = first + 1 + best - at
middle = int(np.median(apart))
for t, k, d, v in zip(at, best, apart, s.max(1)):
    print('%6d | %6d %+6d %.2f%s' % (t, first + 1 + k, d, v, '' if abs(d - middle) <= 5 else '   (another moment looks more like it)'))
near = np.abs(apart - middle) <= 5
third = len(near) // 3
print('apart by %d: %d of %d moments within 5 frames; first third %.1f, last third %.1f' % (middle, near.sum(), len(near), apart[:third][near[:third]].mean(), apart[-third:][near[-third:]].mean()))
