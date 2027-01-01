#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""Virtua Fighter 2 here beside a capture of a real board (docs/MODEL2.md, "Beside captures of real boards"): how many frames later than
ours each moment of the video comes, followed through the whole of it. Within a scene that says how many pictures a second the board
shows; from one scene to the next, how much longer a load took there. Needs numpy and ffmpeg. The video is not kept here: fetch it.
  vf2-headless ... --frames 17000 --small ours.raw
  beside.py ours.raw VIDEO --crop W:H:X:Y --later FRAMES [--near 60] [--from SECONDS] [--for SECONDS] [--rate 57.524] [--every 4]
--later is a first guess, right within --near: the video's time in frames less the number of our frame that shows the same."""
import argparse
import subprocess

import numpy as np

W, H, CLOCK = 62, 48, 16e6 / 656 / 424
ap = argparse.ArgumentParser()
ap.add_argument('ours'); ap.add_argument('video'); ap.add_argument('--crop', required=True)
ap.add_argument('--from', dest='start', type=float, default=0); ap.add_argument('--for', dest='length', type=float, default=1e4)
ap.add_argument('--rate', type=float, default=CLOCK); ap.add_argument('--every', type=int, default=4)
ap.add_argument('--later', type=int, required=True); ap.add_argument('--near', type=int, default=60)
a = ap.parse_args()


def alike(v):  # (without the credits' lines at the foot; brightness and contrast taken out)
    v = np.asarray(v, np.float32)[:, :42].reshape(len(v), -1)
    v = v - v.mean(1, keepdims=True)
    return v / (np.linalg.norm(v, axis=1, keepdims=True) + 200)


ours = alike(np.fromfile(a.ours, np.uint8).reshape(-1, H, W, 3))
# (every frame of the video as it was taken, with its time)
fps = [float(x) / float(y) for x, y in [subprocess.run(['ffprobe', '-v', 'error', '-select_streams', 'v', '-show_entries', 'stream=avg_frame_rate', '-of',
       'csv=p=0', a.video], capture_output=True, text=True, check=True).stdout.strip().strip(',').split('/')]][0]
raw = subprocess.run(['ffmpeg', '-v', 'error', '-ss', str(a.start), '-t', str(a.length), '-i', a.video, '-vf', f'crop={a.crop},scale={W}:{H}:flags=area',
                      '-f', 'rawvideo', '-pix_fmt', 'rgb24', '-'], capture_output=True, check=True).stdout
video = np.frombuffer(raw, np.uint8).reshape(-1, H, W, 3)[::a.every]
seconds = a.start + np.arange(len(video)) * a.every / fps
theirs = alike(video)
# At each moment the picture of ours `apart` frames from the expected one, for every `apart` near --later; then the way through them all
# that is most alike in sum, where each frame's change of `apart` costs a little and a jump costs no more than a set sum
span = np.arange(-a.near, a.near + 1)
expected = np.round(seconds * a.rate).astype(int) - a.later
index = expected[:, None] + span[None, :]
inside = (index >= 0) & (index < len(ours))
like = np.full(index.shape, -1.0)
for i in range(len(theirs)):
    like[i, inside[i]] = ours[index[i, inside[i]]] @ theirs[i]
cost = np.minimum(np.abs(span[:, None] - span[None, :]) * .02, .6)
total, back = like[0].copy(), []
for row in like[1:]:
    ways = total[None, :] - cost
    back.append(ways.argmax(1))
    total = ways.max(1) + row
way = [int(total.argmax())]
for b in reversed(back):
    way.append(int(b[way[-1]]))
way = np.array(way[::-1])
apart = -span[way] + a.later
score = like[np.arange(len(way)), way]
# (how much worse 6 frames either way would be: a still picture says nothing)
worse = np.array([row[w] - max(row[max(w - 6, 0)], row[min(w + 6, len(span) - 1)]) for row, w in zip(like, way)])
sure = (score > .6) & (worse > .01)
print(f'{len(way)} moments, {sure.sum()} sure; {score[sure].mean():.3f} alike')
begin = 0
places = np.flatnonzero(sure)
scenes = np.split(places, np.flatnonzero(np.abs(np.diff(apart[places])) > 2) + 1)
last = None
for g in scenes:
    if len(g) < 6:
        continue
    t, d = seconds[g], apart[g]
    slope = a.rate - np.polyfit(t, d, 1)[0] if t[-1] - t[0] > 6 else None
    print('%7.2f to %7.2f s | ours %6d to %6d | %4d moments | later by %6.1f to %6.1f%s%s' % (t[0], t[-1], expected[g[0]] + span[way[g[0]]], expected[g[-1]] + span[way[g[-1]]], len(g),
          d[:5].mean(), d[-5:].mean(), '' if last is None else '  (%+.1f)' % (d[:5].mean() - last), '' if slope is None else '  %.2f a second' % slope))
    last = d[-5:].mean()
