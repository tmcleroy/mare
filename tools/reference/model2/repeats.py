#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""Does a real board drop pictures in a fight? A capture at 60 a second of a board that shows 57.524 has to show 2.48 of them twice every
second, evenly, about 24.2 apart. A picture the game was too late for makes one more, out of turn. This finds the repeats while the picture
moves, and counts those that do not fit the even ones (docs/MODEL2.md, "Beside captures of real boards"). Needs numpy and ffmpeg.
  repeats.py VIDEO --crop W:H:X:Y [--from SECONDS] [--for SECONDS]"""
import argparse
import subprocess

import numpy as np

ap = argparse.ArgumentParser()
ap.add_argument('video'); ap.add_argument('--crop', required=True)
ap.add_argument('--from', dest='start', type=float, default=0); ap.add_argument('--for', dest='length', type=float, default=1e4)
ap.add_argument('--rate', type=float, default=16e6 / 656 / 424)
a = ap.parse_args()
W, H = 124, 90
top, low = subprocess.run(['ffprobe', '-v', 'error', '-select_streams', 'v', '-show_entries', 'stream=r_frame_rate', '-of', 'csv=p=0', a.video],
                          capture_output=True, text=True, check=True).stdout.strip().strip(',').split('/')
fps = float(top) / float(low)
raw = subprocess.run(['ffmpeg', '-v', 'error', '-ss', str(a.start), '-t', str(a.length), '-i', a.video, '-vf', f'crop={a.crop},scale={W}:{H}:flags=area',
                      '-f', 'rawvideo', '-pix_fmt', 'gray', '-'], capture_output=True, check=True).stdout
v = np.frombuffer(raw, np.uint8).reshape(-1, H, W)
step = np.array([np.abs(v[i + 1].astype(np.int16) - v[i]).mean() for i in range(len(v) - 1)])
around = np.array([np.median(step[max(0, i - 6):i + 7]) for i in range(len(step))])
moving = around > .8
again = moving & (step < around * .25)
even = fps / (fps - a.rate)  # (frames of the video between two repeats that only the rates make)
seconds, late, expected = moving.sum() / fps, [], moving.sum() / even
at = np.flatnonzero(again)
# (a repeat belongs to the even ones when another is a whole number of them away, near it on either side)
for i in at:
    near = at[(np.abs(at - i) > 10) & (np.abs(at - i) < even * 4.5)]
    off = np.abs((near - i) / even - np.round((near - i) / even)) * even
    if not (off < 2.6).any():
        late.append(a.start + i / fps)
print(f'{fps:.3f} a second; {seconds:.0f} s that move; {len(at)} repeats, {expected:.0f} from the rates alone; {len(late)} out of turn')
print(' '.join('%.2f' % t for t in late))
