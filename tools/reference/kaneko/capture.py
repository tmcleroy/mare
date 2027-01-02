#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""Heavy Unit beside a capture of a real board (docs/KANEKO.md). Needs ffmpeg.

  capture.py refresh VIDEO [--crop W:H:X:Y]   the board's pictures a second, from a capture at 60 a second of something that moves at every frame:
                                              the capture has to show some of them twice, evenly, and how far apart says how many there are
  capture.py title VIDEO...                   which step of the title's fade is shown as its last letter comes in. The letters are sprites and the
                                              fade is the palette, so this is how late the one is against the other. VIDEO: a few seconds about
                                              one title each, or this port's own pictures as ffmpeg takes them (PREFIX%05d.png)
"""
import argparse
import cmath
import collections
import re
import statistics
import subprocess


def refresh(video, crop):
    said = subprocess.run(['ffmpeg', '-v', 'error', '-i', video, '-vf', (f'crop={crop},' if crop else '') +
                           'scale=450:280,tblend=all_mode=difference,signalstats,metadata=print:key=lavfi.signalstats.YAVG:file=-', '-f', 'null', '-'],
                          capture_output=True, text=True, check=True).stdout
    change = [float(v) for v in re.findall(r'YAVG=([\d.]+)', said)]
    least = min(change)
    change = [v - least for v in change]
    # a picture shown twice: next to no change, among pictures that change
    about = [statistics.median(change[i - 3:i] + change[i + 1:i + 4]) if 3 <= i < len(change) - 3 else 0 for i in range(len(change))]
    twice = {i for i in range(len(change)) if about[i] > 0.5 and change[i] < 0.35 * about[i]}

    def even(places, period):
        return abs(sum(cmath.exp(2j * cmath.pi * i / period) for i in places)) / max(1, len(places))
    periods = [10 + k * 0.002 for k in range(25000)]
    rough = max(periods, key=lambda p: even(twice, p))
    near = [s * int(n * rough) for n in (1, 2) for s in (-1, 1)]
    kept = [i for i in twice if sum(i + d in twice or i + d + 1 in twice for d in near) > 1] # (one that stands alone is the game's own stillness)
    period = max((rough - 0.5 + k * 0.0005 for k in range(2000)), key=lambda p: even(kept, p))
    print(f'{video}: {len(change)} pictures, {len(twice)} shown twice, {len(kept)} of them evenly: one in {period:.3f} '
          f'(evenness {even(kept, period):.2f}): {60 - 60 / period:.3f} pictures a second')


def title(video):
    w, h = 320, 240
    raw = subprocess.run(['ffmpeg', '-v', 'error', '-i', video, '-vf', f'scale={w}:{h},format=rgb24', '-f', 'rawvideo', '-'],
                         capture_output=True, check=True).stdout
    seen = []
    for f in range(len(raw) // (w * h * 3)):
        b = raw[f * w * h * 3:(f + 1) * w * h * 3]
        back = [statistics.mean(v for y in range(175, 215, 4) for v in b[y * w * 3 + k:(y + 1) * w * 3:3]) for k in range(3)]
        edge = next((x for x in range(w - 1, 0, -1)
                     if sum(sum(abs(b[(y * w + x) * 3 + k] - back[k]) for k in range(3)) > 110 for y in range(120, 134, 2)) > 1), 0)
        if sum(back) > 500: # (the fade is from white)
            seen.append((back, edge * 0.8))
    for (was, before), (now, after) in zip(seen, seen[1:]):
        if before > 251.5 and 247.5 <= after <= 251.5: # (its right edge, which comes in some four dots a frame and stops at 236)
            steps = [a - b for a, b in zip(now, was)]
            most = max(range(3), key=lambda k: abs(steps[k]))
            return ('red', 'green', 'blue')[most] if abs(steps[most]) > 6 else 'none'
    return None


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('what', choices=('refresh', 'title'))
    ap.add_argument('video', nargs='+')
    ap.add_argument('--crop')
    a = ap.parse_args()
    if a.what == 'refresh':
        for video in a.video:
            refresh(video, a.crop)
        return
    steps = collections.Counter()
    for video in a.video:
        step = title(video)
        print(f'{video}: {step or "no title found"}')
        steps[step] += step is not None
    print(', '.join(f'{k} {v}' for k, v in steps.most_common() if k))


main()
