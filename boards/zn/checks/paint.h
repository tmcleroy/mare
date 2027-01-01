// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The hit boxes drawn on a check's pictures.
#pragma once
#include "../../../runtime/game.h"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace mare {

// A box as the front end shows it, on the board's own picture: seen through, with an edge (`edges`: that alone, to see what it lies on)
inline void Paint(std::vector<uint32_t> &picture, const HitBox &box, bool edges = false) {
    float at[16][2] = {{box.x0, box.y0}, {box.x1, box.y0}, {box.x1, box.y1}, {box.x0, box.y1}};
    const int corners = box.corners ? box.corners : 4;
    if (box.corners) {
        std::copy(&box.corner[0][0], &box.corner[0][0] + box.corners * 2, &at[0][0]);
    }
    const uint32_t colour = box.kind == HitBox::Strike ? 0xFF0000FFu : 0xFFFF6000u;
    for (int y = 0; y < Board::kHeight; y++) {
        for (int x = 0; x < Board::kWidth; x++) {
            const float px = static_cast<float>(x) + 0.5f, py = static_cast<float>(y) + 0.5f;
            bool in = false, edge = false;
            for (int i = 0, j = corners - 1; i < corners; j = i++) {
                const float ax = at[j][0], ay = at[j][1], bx = at[i][0], by = at[i][1];
                in ^= (ay > py) != (by > py) && px < (bx - ax) * (py - ay) / (by - ay) + ax;
                const float dx = bx - ax, dy = by - ay, long2 = std::max(dx * dx + dy * dy, 0.01f);
                const float t = std::clamp(((px - ax) * dx + (py - ay) * dy) / long2, 0.0f, 1.0f), ex = ax + t * dx - px, ey = ay + t * dy - py;
                edge |= ex * ex + ey * ey < 1;
            }
            uint32_t &p = picture[static_cast<size_t>(y) * Board::kWidth + static_cast<size_t>(x)];
            p = edge ? colour : in && !edges ? ((p >> 1 & 0x7F7F7Fu) + (colour >> 1 & 0x7F7F7Fu)) | 0xFF000000u : p;
        }
    }
}

} // namespace mare
