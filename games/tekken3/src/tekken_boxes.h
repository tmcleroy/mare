// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The hit boxes of the four Tekkens, whose hits are judged by one routine (0x2337C, 0x175888, 0x1A64C0, 0x115C88 in turn). A body is upright cylinders on its joints:
// a middle, how far it reaches up and down, and a radius. An attack is up to four lines, each from where a fist, foot or knee was a frame ago to
// where it is: with no thickness, and there only in the frames it can hit. A line hits where it comes within a cylinder.
#pragma once

#include "../../../runtime/hit_boxes.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace mare::tekken {

struct BoxPlaces {
    uint32_t player1, playerSize;
    uint32_t count;               // (from here on in a player's record) how many lines, a byte
    uint32_t lines;               // 24 bytes each: from, to
    uint32_t body;                // 20 bytes each: the middle, the reach up and down (16 bits), the radius squared
    uint32_t bodies;
    uint32_t camera;              // a matrix, and its place 20 bytes on
    int far;                      // the picture's distance ...
    uint32_t farAt;               // ... or where the game keeps it, one that changes it with the stage
    // Attacks that leave the body (breath, bolts) have lists of their own, one for the two sides each
    uint32_t move, kind;          // the player's move, and the byte in it (24 or 25: such an attack); 0: the game has none
    uint32_t bolts[2], boltCounts[2];
    uint32_t fighter;             // where the player's fighter is, in a game where 24 is one for fighter 20 alone; 0: for all
    float middle = 256;           // across, on the board's picture
};

inline void HitBoxes(const Board &b, const BoxPlaces &p, std::vector<HitBox> &out) {
    constexpr uint32_t kRam = 0x3FFFFF;
    const auto word = [&](uint32_t at) {
        uint32_t v;
        std::memcpy(&v, &b.Ram()[at & (kRam & ~3u)], 4);
        return static_cast<int32_t>(v);
    };
    const auto half = [&](uint32_t at) { return static_cast<int16_t>(b.Ram()[at & kRam] | b.Ram()[(at + 1) & kRam] << 8); };
    const float far = static_cast<float>(p.farAt ? word(p.farAt) : p.far);
    struct Seen {
        float x, y, scale; // (scale 0: behind the camera)
    };
    const auto seen = [&](const float (&v)[3]) {
        float to[3];
        for (uint32_t row = 0; row < 3; row++) {
            to[row] = static_cast<float>(word(p.camera + 20 + 4 * row));
            for (uint32_t i = 0; i < 3; i++) {
                to[row] += static_cast<float>(half(p.camera + 6 * row + 2 * i)) * v[i] / 4096;
            }
        }
        const float scale = to[2] < 16 ? 0 : far / to[2];
        return Seen{p.middle + to[0] * scale, 120 + to[1] * scale, scale};
    };
    const auto show = [&](const float (&points)[4][2], int count, HitBox::Kind kind) { out.push_back(hitboxes::Outline(points, count, kind)); };
    for (uint32_t n = 0; n < 2; n++) {
        const uint32_t at = p.player1 + n * p.playerSize;
        for (uint32_t i = 0; i < p.bodies; i++) {
            const uint32_t part = at + p.body + 20 * i;
            const float x = static_cast<float>(word(part)), y = static_cast<float>(word(part + 4)), z = static_cast<float>(word(part + 8));
            const float reach = half(part + 12), radius = std::sqrt(static_cast<float>(std::max(word(part + 16), 0)));
            const Seen top = seen({x, y - reach, z}), low = seen({x, y + reach, z});
            if (radius > 0 && top.scale > 0 && low.scale > 0) {
                show({{top.x - radius * top.scale, top.y}, {top.x + radius * top.scale, top.y}, {low.x + radius * low.scale, low.y}, {low.x - radius * low.scale, low.y}},
                     4, HitBox::Hurt);
            }
        }
    }
    for (uint32_t n = 0; n < 2; n++) {
        const uint32_t at = p.player1 + n * p.playerSize;
        uint32_t lines = at + p.lines;
        int count = std::min<int>(b.Ram()[at + p.count], 4);
        if (p.move) {
            const uint32_t move = static_cast<uint32_t>(word(at + p.move));
            const uint8_t kind = move >> 24 == 0x80 ? b.Ram()[(move + p.kind) & kRam] : 0;
            if (kind == 25 || (kind == 24 && (!p.fighter || half(at + p.fighter) == 20))) {
                const int side = half(at + 20) != 0;
                lines = p.bolts[side];
                count = std::clamp(word(p.boltCounts[side]), 0, 16);
            }
        }
        for (int i = 0; i < count; i++) {
            const uint32_t line = lines + 24u * static_cast<uint32_t>(i);
            const Seen from = seen({static_cast<float>(word(line)), static_cast<float>(word(line + 4)), static_cast<float>(word(line + 8))});
            const Seen to = seen({static_cast<float>(word(line + 12)), static_cast<float>(word(line + 16)), static_cast<float>(word(line + 20))});
            if (from.scale > 0 && to.scale > 0) {
                show({{from.x, from.y}, {to.x, to.y}}, 2, HitBox::Strike);
            }
        }
    }
}

} // namespace mare::tekken
