#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#
# The launcher's icons: Lucide's (https://lucide.dev, ISC licence, lucide/LICENSE), the maintainer's choice of 2026-12-27, so that all
# of them look alike. An icon that is needed and that Lucide doesn't have is drawn in panel/ to its rules: a square of 24, a round
# line of 2, 2 between things. Writes launcher/src/icon_paths.inc.
#
#   python3 assets/icons/icons.py
#
# To add one: its SVG from the lucide-static package to lucide/, a line below, `extern const Icon` in front_draw.h.
import os
import re

here = os.path.dirname(os.path.abspath(__file__))
ICONS = {
    'kHome': 'house', 'kPad': '../panel/six-buttons', 'kGrid': 'layout-grid', 'kStar': 'star', 'kReplay': 'history', 'kNet': 'globe',
    'kTv': '../panel/tv', 'kNote': '../panel/help', 'kCog': 'settings', 'kCross': 'x', 'kSearch': 'search', 'kPlay': 'play', 'kSliders': 'sliders-horizontal',
    'kRecord': 'circle-dot', 'kFilter': 'list-filter', 'kPane': 'panel-right', 'kCards': 'grid-2x2', 'kList': 'list',
    'kFlow': 'gallery-horizontal', 'kPlus': 'plus', 'kMinus': 'minus', 'kDice': 'dices', 'kDown': 'arrow-down', 'kUp': 'arrow-up',
    'kLeft': 'chevron-left', 'kRight': 'chevron-right', 'kChevron': 'chevron-down', 'kTick': 'check', 'kFolder': 'folder',
    'kDots': 'ellipsis', 'kPicture': 'image', 'kSort': 'arrow-up-down', 'kStarOn': 'star', 'kStack': 'layers', 'kStop': '../panel/stop'}
FILLED = {'kPlay', 'kStarOn', 'kStop'}


def path_of(tag, a):
    """Any of an icon's elements as a path."""
    n = lambda k, other=0.0: float(a.get(k, other))
    f = lambda *v: ' '.join(f'{x:g}' for x in v)
    if tag == 'path':
        return a['d']
    if tag == 'line':
        return f'M{f(n("x1"), n("y1"))}L{f(n("x2"), n("y2"))}'
    if tag == 'circle':
        x, y, r = n('cx'), n('cy'), n('r')
        return f'M{f(x - r, y)}A{f(r, r, 0, 0, 1, x + r, y)}A{f(r, r, 0, 0, 1, x - r, y)}Z'
    if tag == 'rect':
        x, y, w, h = n('x'), n('y'), n('width'), n('height')
        r = n('rx', a.get('ry', 0))
        if not r:
            return f'M{f(x, y)}H{f(x + w)}V{f(y + h)}H{f(x)}Z'
        c = lambda to_x, to_y: f'A{f(r, r, 0, 0, 1, to_x, to_y)}'
        return f'M{f(x + r, y)}H{f(x + w - r)}{c(x + w, y + r)}V{f(y + h - r)}{c(x + w - r, y + h)}H{f(x + r)}{c(x, y + h - r)}V{f(y + r)}{c(x + r, y)}Z'
    raise SystemExit(f'{tag}: not known here')


out = ['// SPDX-License-Identifier: GPL-3.0-only', '// Copyright (C) 2026 Tommy McLeroy. Part of MARE.', '//', '// Made by assets/icons/icons.py: edit that, not this. Lucide icons (ISC licence, THIRD_PARTY_NOTICES.md) but kPad.']
for name, file in ICONS.items():
    text = re.sub(r'<!--.*?-->', '', open(os.path.join(here, 'lucide', file + '.svg')).read(), flags=re.S)
    parts = [path_of(tag, dict(re.findall(r'([\w-]+)="([^"]*)"', rest))) for tag, rest in re.findall(r'<(path|line|circle|rect|polyline|polygon|ellipse)\b([^>]*)>', text)]
    # (a part's first m is from nought, not from where the part before ended; pairs after it are lines from there on)
    number = r'[ ,]*(-?(?:\d+\.?\d*|\.\d+))'
    path = ''.join(re.sub(r'^\s*m' + number + number + r'(?=([\s,]*[-\d.])?)', lambda m: f'M{m[1]} {m[2]}' + ('l' if m[3] else ''), p) for p in parts)
    if re.search('[qQtT]', path) or path[0] != 'M':
        raise SystemExit(f'{file}: a command the launcher does not draw')
    out.append(f'const Icon {name}{{"{path}"{", true" if name in FILLED else ""}}};')
open(os.path.join(here, '../../launcher/src/icon_paths.inc'), 'w').write('\n'.join(out) + '\n')
