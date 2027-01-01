#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# Our board beside a video of a real one, frame by frame (docs/ZN.md, "The ZN-2 beside footage of real boards"). Needs numpy, ffmpeg
# and the probe (cmake --build build --target mare-zn-probe). The videos are not kept here: fetch them yourself.
#   compare.py video VIDEO OUT.npy [--filter FILTER] [--from SECONDS] [--for SECONDS]
#       each frame of a video as a small picture. FILTER, for ffmpeg, cuts the game's picture out: a capture's borders (crop=...),
#       or a filmed screen's corners (perspective=x0:y0:x1:y1:x2:y2:x3:y3:sense=source, top left, top right, bottom left, bottom right)
#   compare.py ours GAME FRAMES OUT.npy [--roms FOLDER]
#       the same from our board, left alone from power on
#   compare.py scenes FILE.npy...
#       how many frames each lit scene lasts, and the dark between them: for a clean capture
#   compare.py steps VIDEO.npy OURS.npy...
#       which of our frames each second of the video looks most like. While the offset stays the same the two run at one speed;
#       a still picture (a title) fits many frames, so its offset means nothing. For a filmed screen
# For the two in docs/ZN.md:
#   EX 2:          --filter crop=960:720:160:0
#   Rival Schools: --filter perspective=211:33:654:69:221:402:647:381:sense=source --from 20 --for 178
import argparse
import os
import subprocess
import sys

import numpy as np

W, H, SECOND = 32, 24, 60


def video(a):
    cut = a.filter + ',' if a.filter else ''
    command = ['ffmpeg', '-v', 'error', '-ss', str(a.start), '-i', a.video] + (['-t', str(a.length)] if a.length else [])
    command += ['-vf', '%sscale=%d:%d:flags=area' % (cut, W, H), '-fps_mode', 'passthrough', '-f', 'rawvideo', '-pix_fmt', 'rgb24', '-']
    raw = subprocess.run(command, check=True, stdout=subprocess.PIPE).stdout
    np.save(a.out, np.frombuffer(raw, np.uint8).reshape(-1, H, W, 3))


def ours(a):
    root = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..')
    sys.path.insert(0, os.path.join(root, 'tools', 'probe'))
    from probe import Probe
    p = Probe(a.game, **({'roms': os.path.abspath(a.roms)} if a.roms else {}))
    small = []
    for _ in range(a.frames):
        p.run(1)
        q = p.picture()[:, :, :3]
        h, w = q.shape[0] // H, q.shape[1] // W
        small.append(q[:h * H, :w * W].reshape(H, h, W, w, 3).mean((1, 3)).astype(np.uint8))
    np.save(a.out, np.array(small))


def scenes(a):
    for name in a.files:
        lit = np.load(name).mean((1, 2, 3)) > 2.5
        edges = [0] + list(np.flatnonzero(lit[1:] != lit[:-1]) + 1) + [len(lit)]
        runs = [(s, e - s) for s, e in zip(edges, edges[1:]) if lit[s] and e - s > 90]
        print(name, 'scenes', [int(n) for _, n in runs], 'dark', [int(b[0] - a_[0] - a_[1]) for a_, b in zip(runs, runs[1:])])


def shape(name):
    x = np.load(name)[:, 2:-2, 2:-2].astype(np.float64).mean(3)
    x = x.reshape(len(x), -1)
    x -= x.mean(1, keepdims=True)
    return x / (np.sqrt((x * x).sum(1, keepdims=True)) + 60)


def steps(a):
    v = shape(a.video)
    table = []
    for name in a.files:
        o = shape(name)
        like = np.einsum('ik,jk->ij', v, o)
        rows = []
        for s in range(0, len(v) - SECOND, SECOND):
            fit = sum(like[s + k, k:len(o) - SECOND + k] for k in range(0, SECOND, 2)) / (SECOND / 2)
            best = int(fit.argmax())
            rows.append('%6d %6d %.2f' % (best, best - s, fit[best]) if fit[best] > a.least else '%6s %6s %4s' % ('-', '-', '-'))
        table.append(rows)
    print('video | ' + ' | '.join('%s: frame, offset, likeness' % os.path.basename(n) for n in a.files))
    for i, row in enumerate(zip(*table)):
        if any('.' in cell for cell in row):
            print('%5d | %s' % (i * SECOND, ' | '.join(row)))


parser = argparse.ArgumentParser()
sub = parser.add_subparsers(required=True)
s = sub.add_parser('video')
s.add_argument('video'); s.add_argument('out'); s.add_argument('--filter')
s.add_argument('--from', dest='start', type=float, default=0); s.add_argument('--for', dest='length', type=float)
s.set_defaults(run=video)
s = sub.add_parser('ours')
s.add_argument('game'); s.add_argument('frames', type=int); s.add_argument('out'); s.add_argument('--roms')
s.set_defaults(run=ours)
s = sub.add_parser('scenes')
s.add_argument('files', nargs='+'); s.set_defaults(run=scenes)
s = sub.add_parser('steps')
s.add_argument('video'); s.add_argument('files', nargs='+'); s.add_argument('--least', type=float, default=.6)
s.set_defaults(run=steps)
a = parser.parse_args()
a.run(a)
