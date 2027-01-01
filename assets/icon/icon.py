#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#
# MARE's logo: MA over RE in blocks with a side to them (design 2, treatments L and D of the sheets drawn for it; the maintainer's choice of
# 2026-12-27, for now: one drawn by hand is to come). Written as the app's icon (icon.svg), as logo.svg (no tile), and as
# the shapes the launcher draws (launcher/src/logo_shape.h). The colours are docs/BRAND.md's, with white laid over them.
#
#   python3 assets/icon/icon.py && <recomp-common>/tools/make_icons.sh assets/icon/icon.svg assets/icon
#
# The SVGs have only plain polygons (no holes, no transform=), as make_icons.sh's renderer needs; the tile, the only shape with
# rx="224", is what make_icons.sh leaves out of icon_png.h.
import os

GREEN, PINK, GROUND = 0x00ff00, 0xff33cc, 0x0d1016
WHITE_OVER, SIDE_OVER_GROUND = .4, .34  # (the treatment: white over the colour; the side, that at 34 % over the ground)
DEPTH, GAP = 11, 12
# Letters on squares of 100, each of polygons without holes: the A and the R are two halves that overlap by a strip
LETTERS = {
    'M': [[(0, 0), (27, 0), (50, 30), (73, 0), (100, 0), (100, 100), (70, 100), (70, 52), (50, 78), (30, 52), (30, 100), (0, 100)]],
    'A': [[(24, 0), (52, 0), (52, 28), (31, 28), (31, 50), (52, 50), (52, 76), (31, 76), (31, 100), (0, 100), (0, 24)],
          [(48, 0), (76, 0), (100, 24), (100, 100), (69, 100), (69, 76), (48, 76), (48, 50), (69, 50), (69, 28), (48, 28)]],
    'R': [[(0, 0), (52, 0), (52, 26), (31, 26), (31, 45), (52, 45), (52, 69), (31, 69), (31, 100), (0, 100)],
          [(48, 0), (76, 0), (100, 22), (100, 50), (86, 63), (100, 78), (100, 100), (69, 100), (69, 80), (58, 69), (48, 69), (48, 45),
           (69, 45), (69, 26), (48, 26)]],
    'E': [[(0, 0), (100, 0), (100, 26), (31, 26), (31, 38), (88, 38), (88, 62), (31, 62), (31, 74), (100, 74), (100, 100), (0, 100)]]}
WORD = (('M', 0, 0, GREEN), ('A', 1, 0, GREEN), ('R', 0, 1, PINK), ('E', 1, 1, PINK))
SIZE = 200 + GAP + DEPTH  # (the whole drawing, square)


def mix(a, b, share):
    """Colour a with b laid over it, `share` of it."""
    return sum(round((a >> s & 255) * (1 - share) + (b >> s & 255) * share) << s for s in (16, 8, 0))


def area(points):
    return sum(a[0] * b[1] - b[0] * a[1] for a, b in zip(points, points[1:] + points[:1]))


shapes = []  # (colour, points): the sides first, the faces over them
for face in (False, True):
    for letter, column, row, colour in WORD:
        light = mix(colour, 0xffffff, WHITE_OVER)
        for part in LETTERS[letter]:
            points = [(x + column * (100 + GAP), y + row * (100 + GAP)) for x, y in part]
            if face:
                shapes.append((light, points))
                continue
            dark = mix(GROUND, light, SIDE_OVER_GROUND)
            shapes.append((dark, [(x + DEPTH, y + DEPTH) for x, y in points]))
            for a, b in zip(points, points[1:] + points[:1]):  # (each edge, drawn along to the back)
                quad = [a, b, (b[0] + DEPTH, b[1] + DEPTH), (a[0] + DEPTH, a[1] + DEPTH)]
                if area(quad):
                    shapes.append((dark, quad if area(quad) > 0 else quad[::-1]))


def svg(side, across, tile):
    scale = across / SIZE
    at = (side - across) / 2
    out = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{side}" height="{side}" viewBox="0 0 {side} {side}">',
           '<!-- Made by icon.py: edit that, not this. -->'] + ([f'<rect width="{side}" height="{side}" rx="224" fill="#{GROUND:06x}"/>'] if tile else [])
    for colour, points in shapes:
        out.append('<polygon points="%s" fill="#%06x"/>' % (' '.join('%.1f,%.1f' % (at + x * scale, at + y * scale) for x, y in points), colour))
    return '\n'.join(out + ['</svg>']) + '\n'


here = os.path.dirname(os.path.abspath(__file__))
open(os.path.join(here, 'icon.svg'), 'w').write(svg(1024, 700, True))
open(os.path.join(here, 'logo.svg'), 'w').write(svg(1024, 1024, False))
flat = [p for _, points in shapes for p in points]
with open(os.path.join(here, '../../launcher/src/logo_shape.h'), 'w') as f:
    f.write('''// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// MARE's logo as polygons. Made by assets/icon/icon.py: edit that, not this.
#pragma once

namespace mare {

inline constexpr int kLogoSize = %d; // (the drawing's side)
struct LogoPart {
    unsigned colour;
    int points;
};
// clang-format off
inline constexpr LogoPart kLogoParts[] = {%s};
inline constexpr short kLogoPoints[][2] = {%s};
// clang-format on

} // namespace mare
''' % (SIZE, ', '.join('{0x%06x, %d}' % (c, len(p)) for c, p in shapes), ', '.join('{%d, %d}' % p for p in flat)))
print('#%06x #%06x, sides #%06x #%06x' % tuple([mix(c, 0xffffff, WHITE_OVER) for c in (GREEN, PINK)] + [mix(GROUND, mix(c, 0xffffff, WHITE_OVER), SIDE_OVER_GROUND) for c in (GREEN, PINK)]))
