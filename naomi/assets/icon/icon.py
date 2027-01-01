#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
#
# The Naomicomp icon, written as icon.svg: a NAOMI cartridge, a long flat shell with its board's gold contacts along one
# edge, standing in the machine's own grey case, seen from above at an isometric angle. Drawn from scratch: no maker's
# logo, lettering or label art.
#
#   python3 assets/icon/icon.py && <recomp-common>/tools/make_icons.sh assets/icon/icon.svg assets/icon
#
# The tile and its colours follow recomp-common's docs/ICONS.md. The SVG has only plain polygons (no transform=), as
# make_icons.sh's renderer needs.
import os

DOWN = 42  # (the art a little low of centre)


def face(a, b, c, d, e, f):
    """The affine map of a face: (x, y) in 0..1000 on it to the tile's points."""
    return lambda x, y: (a * x + c * y + e, b * x + d * y + f + DOWN)


def quad(on, x, y, w, h, fill, extra=''):
    pts = [on(x, y), on(x + w, y), on(x + w, y + h), on(x, y + h)]
    return '<polygon points="%s" fill="%s"%s/>' % (' '.join('%.1f,%.1f' % p for p in pts), fill, extra)


def slab(x, y, right, left, deep, top, l, r):
    """A slab whose top's far corner is at x, y: `right` and `left` across, `deep` down"""
    far, east = (x, y), (x + right, y + right / 2)
    west, near = (x - left, y + left / 2), (x + right - left, y + (right + left) / 2)
    def poly(pts, fill):
        return '<polygon points="%s" fill="%s"/>' % (' '.join('%.1f,%.1f' % (px, py + DOWN) for px, py in pts), fill)
    low = lambda p: (p[0], p[1] + deep)
    return [poly([far, east, near, west], top), poly([west, near, low(near), low(west)], l),
            poly([near, east, low(east), low(near)], r)]


out = ['<svg xmlns="http://www.w3.org/2000/svg" width="1024" height="1024" viewBox="0 0 1024 1024">',
       '<!-- Made by icon.py: edit that, not this. -->',
       '<rect width="1024" height="1024" rx="224" fill="#0d1016"/>']
# The machine's case: grey, the vents along its right face
out += slab(512, 330, 320, 320, 110, '#8d97a8', '#6f7888', '#565e6c')
case_right = face(0.32, -0.16, 0, 1, 512, 650)
out += [quad(case_right, 120 + 80 * i, 34, 34, 46, '#000000', ' fill-opacity="0.32"') for i in range(9)]
# The cartridge on it, long and flat: orange, its contacts along the left face
out += slab(572, 220, 260, 320, 80, '#e08a3c', '#c9732e', '#a35a20')
cart_left = face(0.26, 0.13, 0, 1, 252, 380)
out += [quad(cart_left, 90 + 64 * i, 26, 34, 34, '#f0cf78') for i in range(13)]
# A blank label on its top
cart_top = face(0.26, 0.13, -0.32, 0.16, 572, 220)
out.append(quad(cart_top, 200, 200, 600, 600, '#e8ecf2'))
out.append('</svg>')

with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'icon.svg'), 'w') as f:
    f.write('\n'.join(out) + '\n')
