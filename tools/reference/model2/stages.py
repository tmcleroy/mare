#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""Virtua Fighter 2's stages here beside a capture of a real board's whole one-player game (docs/MODEL2.md, "Every stage beside a real
board"). Each round begins with the same view, so that moment is looked for in the capture, stage by stage; then the pictures are put side
by side, to be looked at, and the sound of that moment (the announcer over the music) and of the whole stage is compared. Needs numpy,
ffmpeg and ImageMagick. The capture is not kept here: fetch it.
  vf2-headless ... <the play `jacky` of games/vf2/plays.txt> --frames 13000 --watch 500064:1 --watch 500030:1 --small ours.raw --wav ours.wav > ours.txt
  stages.py find ours.raw ours.txt VIDEO --crop W:H:X:Y OUT_FOLDER          (writes OUT_FOLDER/shots: the --shot options to run ours with again)
  stages.py pairs VIDEO --crop W:H:X:Y OUT_FOLDER                           (ours in OUT_FOLDER/ours-STAGE.png)
  stages.py sound ours.wav VIDEO OUT_FOLDER"""
import json
import re
import subprocess
import sys

import numpy as np

W, H, RATE, R = 62, 48, 57.524, 44100
BANDS = [(30, 120), (120, 300), (300, 800), (800, 2000), (2000, 5000), (5000, 9000), (9000, 14000)]


def small(video, crop, more):
    raw = subprocess.run(['ffmpeg', '-v', 'error', *more, '-i', video, '-vf', f'crop={crop},fps=30,scale={W}:{H}:flags=area', '-pix_fmt', 'rgb24', '-f', 'rawvideo', '-'], capture_output=True, check=True).stdout
    return np.frombuffer(raw, np.uint8).reshape(-1, H, W, 3)


def alike(v):  # (under the health bars; brightness and contrast taken out)
    v = np.asarray(v, np.float32)[:, 9:44].reshape(len(v), -1)
    v = v - v.mean(1, keepdims=True)
    return v / (np.linalg.norm(v, axis=1, keepdims=True) + 1e-3)


def find(raw, text, video, crop, out):
    ours, stage, begins = np.fromfile(raw, np.uint8).reshape(-1, H, W, 3), 0, {}
    for l in open(text):
        m = re.match(r'(\d+): (\w+) is (\d+)', l)
        if m and m[2] == '00500064':
            stage = int(m[3])
        elif m and m[2] == '00500030' and m[3] == '9' and int(m[1]) > 1200:
            begins.setdefault(stage, int(m[1]))  # (the first round's fighting)
    theirs, found = alike(small(video, crop, [])), {}
    for s, f in begins.items():
        frames = np.arange(f - 60, f + 3)
        m = alike(ours[frames]) @ theirs.T
        i, j = np.unravel_index(m.argmax(), m.shape)
        found[s] = (int(frames[i]), j / 30)
        print(f'stage {s:2}: our frame {frames[i]} is the capture\'s {j / 30:.2f} s, alike {m[i, j]:.4f}')
    json.dump(found, open(f'{out}/found.json', 'w'))
    open(f'{out}/shots', 'w').write(' '.join(f'--shot {f}:{out}/ours-{s}.png' for s, (f, _) in found.items()))


def pairs(video, crop, out):
    for s, (_, t) in json.load(open(f'{out}/found.json')).items():
        subprocess.run(['ffmpeg', '-v', 'error', '-y', '-ss', f'{t:.3f}', '-i', video, '-frames:v', '1', '-vf', f'crop={crop},scale=992:768', f'{out}/board-{s}.png'], check=True)
        subprocess.run(['magick', '(', f'{out}/ours-{s}.png', '-filter', 'point', '-resize', '992x768!', ')', f'{out}/board-{s}.png', '+append', f'{out}/pair-{s}.png'], check=True)


def sound(path):
    raw = subprocess.run(['ffmpeg', '-v', 'error', '-i', path, '-ac', '1', '-ar', str(R), '-f', 'f32le', '-'], capture_output=True, check=True).stdout
    return np.frombuffer(raw, np.float32)


def levels(v):
    p = np.abs(np.fft.rfft(v * np.hanning(len(v)))) ** 2
    f = np.fft.rfftfreq(len(v), 1 / R)
    return np.array([10 * np.log10(p[(f >= a) & (f < b)].sum() + 1e-9) for a, b in BANDS])


def heard(wav, video, out):
    x, y = sound(wav), sound(video)
    for s, (f, t) in json.load(open(f'{out}/found.json')).items():
        a, b = x[int((f / RATE - .5) * R):][:int(1.5 * R)], y[int((t - 1) * R):][:int(2.5 * R)]
        n = 1 << 18
        c = np.fft.irfft(np.fft.rfft(b, n) * np.conj(np.fft.rfft(a, n)), n)[:len(b) - len(a)]
        e = np.sqrt(np.convolve(b * b, np.ones(len(a)), 'valid')[:len(c)] * (a * a).sum()) + 1e-9
        best = np.abs(c / e)
        d = levels(x[int(f / RATE * R):][:10 * R]) - levels(y[int(t * R):][:10 * R])
        print(f'stage {s:>2}: the round\'s start {best.max():.2f} alike at {best.argmax() / R * 1000 - 500:+.0f} ms; ten seconds of fight, ours less theirs in dB: ' + ' '.join(f'{v:+.1f}' for v in d))


a = sys.argv[1:]
crop = a.pop(a.index('--crop') + 1) if '--crop' in a else ''
a = [v for v in a if v != '--crop']
{'find': lambda: find(a[1], a[2], a[3], crop, a[4]), 'pairs': lambda: pairs(a[1], crop, a[2]), 'sound': lambda: heard(a[1], a[2], a[3])}[a[0]]()
