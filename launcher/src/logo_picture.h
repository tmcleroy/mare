// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// MARE's logo (logo_shape.h) as a picture side x side, 0xAABBGGRR pixels (red in the low byte, as Dear ImGui's colours
// and recomp-common's MenuIcon have them), its edges smoothed: for the launcher's window icon and the games' in-game
// menu. Header only, no dependencies but the shape.
#pragma once

#include "logo_shape.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace mare {

inline std::vector<uint32_t> LogoPicture(int side) {
    // (each part filled a row at a time on a sheet four times as fine, the later over the earlier)
    constexpr int kFine = 4;
    const int wide = side * kFine;
    const float scale = static_cast<float>(wide) / kLogoSize;
    std::vector<uint32_t> sheet(static_cast<size_t>(wide) * wide, 0);
    const short(*corner)[2] = kLogoPoints;
    std::vector<float> crossings;
    for (const LogoPart &part : kLogoParts) {
        for (int row = 0; row < wide; row++) {
            const float y = (static_cast<float>(row) + .5f) / scale;
            crossings.clear();
            for (int i = 0; i < part.points; i++) {
                const short *one = corner[i], *next = corner[(i + 1) % part.points];
                if ((one[1] <= y) != (next[1] <= y)) {
                    crossings.push_back((one[0] + (y - one[1]) * (next[0] - one[0]) / (next[1] - one[1])) * scale);
                }
            }
            std::sort(crossings.begin(), crossings.end());
            for (size_t i = 0; i + 1 < crossings.size(); i += 2) {
                const int from = std::clamp(static_cast<int>(std::ceil(crossings[i] - .5f)), 0, wide), to = std::clamp(static_cast<int>(std::ceil(crossings[i + 1] - .5f)), from, wide);
                std::fill(sheet.begin() + row * static_cast<ptrdiff_t>(wide) + from, sheet.begin() + row * static_cast<ptrdiff_t>(wide) + to, part.colour | 0xff000000);
            }
        }
        corner += part.points;
    }
    std::vector<uint32_t> out(static_cast<size_t>(side) * side);
    for (int y = 0; y < side; y++) {
        for (int x = 0; x < side; x++) {
            unsigned r = 0, g = 0, b = 0, n = 0;
            for (int i = 0; i < kFine * kFine; i++) {
                const uint32_t c = sheet[static_cast<size_t>(y * kFine + i / kFine) * wide + x * kFine + i % kFine];
                if (c) {
                    r += c >> 16 & 255, g += c >> 8 & 255, b += c & 255, n++;
                }
            }
            if (n) {
                out[static_cast<size_t>(y) * side + x] = (r / n) | (g / n) << 8 | (b / n) << 16 | (n * 255 / (kFine * kFine)) << 24;
            }
        }
    }
    return out;
}

} // namespace mare
