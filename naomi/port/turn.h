// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// A game made for a monitor on its side (game.cfg's `rotate`, degrees clockwise, as MAME's ROT90/ROT270): the board
// draws a 640 x 480 picture whose top is at one side, and the port shows it turned upright
#pragma once
#include <cstdint>
#include <utility>
#include <vector>

namespace port {

// Quarter turns clockwise from game.cfg's degrees (0, 90, 180, 270; anything else 0)
inline int QuarterTurns(int degrees) {
    return degrees == 90 ? 1 : degrees == 180 ? 2 : degrees == 270 ? 3 : 0;
}

// `pixels` (width x height) turned `quarters` clockwise; width and height swapped for a quarter or three
inline std::vector<uint32_t> Turned(const uint32_t *pixels, int &width, int &height, int quarters) {
    const int w = width, h = height;
    if (quarters == 0) {
        return std::vector<uint32_t>(pixels, pixels + static_cast<size_t>(w) * h);
    }
    const int ow = quarters == 2 ? w : h, oh = quarters == 2 ? h : w;
    std::vector<uint32_t> out(static_cast<size_t>(ow) * oh);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            int tx = 0, ty = 0;
            switch (quarters) {
            case 1: tx = h - 1 - y; ty = x; break;
            case 2: tx = w - 1 - x; ty = h - 1 - y; break;
            default: tx = y; ty = w - 1 - x; break;
            }
            out[static_cast<size_t>(ty) * ow + tx] = pixels[static_cast<size_t>(y) * w + x];
        }
    }
    width = ow;
    height = oh;
    return out;
}

} // namespace port
