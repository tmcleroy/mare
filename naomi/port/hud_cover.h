// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// The lines down the picture's sides (the inputs shown, damage) kept clear of the replay viewer's bar: with the bar along the
// bottom, those it would cover are left out (the oldest inputs: the newest are at the top); with the bar up under the health,
// they go below it, as far down as there is room over the frame data's numbers.
#pragma once

#include "../runtime/game.h"

#include <algorithm>
#include <vector>

namespace naomicomp {

inline constexpr float kSideLine = 0.058f;  // (a line's height, of the picture's: its letters and their box)
inline constexpr float kSideFoot = 0.69f;   // (where the frame data's numbers begin: training::Column)

// `top`, `bottom`: what the bar covers, of the picture's height
inline std::vector<HudLine> ClearOfBar(std::vector<HudLine> lines, float top, float bottom) {
    if (bottom - top < 0.05f) {
        return lines; // (none, or the thin line it leaves when it is away)
    }
    const auto side = [](const HudLine &line) { return line.align != 0 && !line.small && line.size <= 1; };
    const auto covered = [&](const HudLine &line) { return line.y < bottom && line.y + kSideLine > top; };
    const bool low = bottom > 0.95f;
    if (low) {
        std::erase_if(lines, [&](const HudLine &line) { return side(line) && covered(line); });
        return lines;
    }
    for (const int align : {-1, 1}) { // (each side's own)
        float first = 1;
        for (const HudLine &line : lines) {
            if (side(line) && line.align == align && covered(line)) {
                first = std::min(first, line.y);
            }
        }
        if (first == 1) {
            continue;
        }
        const float down = bottom + 0.01f - first;
        std::erase_if(lines, [&](HudLine &line) {
            if (!side(line) || line.align != align || line.y < first || line.y >= kSideFoot) {
                return false;
            }
            line.y += down;
            return line.y + kSideLine > kSideFoot;
        });
    }
    return lines;
}

} // namespace naomicomp
