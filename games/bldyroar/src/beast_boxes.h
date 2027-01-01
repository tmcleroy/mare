// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The hit boxes of Bloody Roar and Bloody Roar 2, whose hits are judged by the same routine (0x331EFC; 0x2EA110 in the second): up to eight balls
// on joints of the one who attacks, tried against a ball on each of 11 to 15 of the other's joints. The second game also tries most attacks along
// the way from where each ball was a step before.
#pragma once

#include "../../../runtime/hit_boxes.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace mare::beast {

struct Places {
    // In the scratch memory
    uint32_t player1, playerSize; // the players' records
    uint32_t camera;              // nine 16-bit numbers, 4096 one, the picture's shape in them already; then where the world's middle is
    // In a player's record
    uint32_t joints;              // where its joints are, 80 bytes each
    uint32_t balls;               // (a byte) how many can be hit; the list of them is at kBodyList
    uint32_t swing;               // (a byte) which of its attacks can hit, 0xFF none: it is none again from the step that hits
    uint32_t before;              // where the joints were a step before, 28 bytes each (0: not tried)
    uint32_t how, straight;       // and the bit that says this attack isn't either
    uint32_t hit, hitBits;        // what says an attack hit in this step,
    bool hitIsOthers;             // (in the record of the one it hit)
    uint32_t short2, short2Bit;   // the bit that leaves the list's last two out (0: none does)
    float middleX, middleY;       // the picture's
};

constexpr uint32_t kBodyList = 16, kAttackList = 20; // 4 bytes a ball: whether it is there (an attack's), the joint, and 16 bits of reach

inline void Boxes(const Board &b, const Places &is, std::vector<HitBox> &out) {
    const auto read = [](const uint8_t *from, auto &value) { std::memcpy(&value, from, sizeof value); };
    const auto scratch = [&](uint32_t at) {
        uint32_t v;
        read(&b.Scratch()[at], v);
        return v;
    };
    const uint8_t *ram = &b.Ram()[0];
    constexpr uint32_t kRam = 0x3FFFFF, kFar = 360;
    struct Point {
        float v[3];
    };
    struct Ball {
        float x, y, across, up;
        bool seen;
    };
    float m[3][3], t[3];
    for (uint32_t row = 0; row < 3; row++) {
        for (uint32_t i = 0; i < 3; i++) {
            int16_t v;
            read(&b.Scratch()[is.camera + 6 * row + 2 * i], v);
            m[row][i] = static_cast<float>(v) / 4096;
        }
        t[row] = static_cast<float>(static_cast<int32_t>(scratch(is.camera + 20 + 4 * row)));
    }
    const float wide = std::hypot(m[0][0], m[0][1], m[0][2]), high = std::hypot(m[1][0], m[1][1], m[1][2]);
    const auto seen = [&](const Point &p, float reach) {
        float s[3];
        for (int row = 0; row < 3; row++) {
            s[row] = m[row][0] * p.v[0] + m[row][1] * p.v[1] + m[row][2] * p.v[2] + t[row];
        }
        const float scale = s[2] < 100 ? 0 : static_cast<float>(kFar) / s[2];
        return Ball{is.middleX + s[0] * scale, is.middleY + s[1] * scale, reach * scale * wide, reach * scale * high, scale > 0};
    };
    const auto draw = [&](const Ball &at, HitBox::Kind kind) {
        if (at.seen) {
            out.push_back({at.x - at.across, at.y - at.up, at.x + at.across, at.y + at.up, kind, true});
        }
    };
    for (uint32_t n = 0; n < 2; n++) {
        const uint32_t own = is.player1 + n * is.playerSize, other = is.player1 + (1 - n) * is.playerSize;
        const uint32_t joints = scratch(own + is.joints) & kRam, body = scratch(own + kBodyList) & kRam, attack = scratch(own + kAttackList) & kRam;
        if (!joints || !body || joints > kRam - 0x4000 || body > kRam - 0x100 || attack > kRam - 0x100) {
            continue;
        }
        const auto joint = [&](uint32_t which) {
            Point p;
            for (uint32_t i = 0; i < 3; i++) {
                int32_t v;
                read(&ram[joints + 80 * which + 52 + 4 * i], v);
                p.v[i] = static_cast<float>(v);
            }
            return p;
        };
        const auto reach = [&](uint32_t entry) {
            int16_t v;
            read(&ram[entry + 2], v);
            return static_cast<float>(v);
        };
        int balls = static_cast<int8_t>(b.Scratch()[own + is.balls]);
        if (is.short2Bit && (scratch(own + is.short2) & is.short2Bit)) {
            balls -= 2;
        }
        for (uint32_t i = 0; static_cast<int>(i) < std::min(balls, 24); i++) {
            draw(seen(joint(ram[body + 4 * i + 1] & 0x7F), reach(body + 4 * i)), HitBox::Hurt);
        }
        const bool hit = scratch((is.hitIsOthers ? other : own) + is.hit) & is.hitBits;
        if (!attack || (b.Scratch()[own + is.swing] == 0xFF && !hit)) {
            continue;
        }
        const uint32_t before = is.before && !(scratch(own + is.how) & is.straight) ? scratch(own + is.before) & kRam : 0;
        for (uint32_t i = 0; i < 8; i++) {
            const uint32_t entry = attack + 4 * i;
            if (ram[entry] == 0xFF) {
                break;
            }
            const float size = reach(entry);
            if (ram[entry] == 0xFE || size <= 1) { // (1: a throw, which asks only how near they are)
                continue;
            }
            const uint32_t which = ram[entry + 1] & 0x7F;
            const Ball now = seen(joint(which), size);
            draw(now, HitBox::Strike);
            if (before && before < kRam - 0x1000 && now.seen) {
                Point p;
                for (uint32_t k = 0; k < 3; k++) {
                    int16_t v;
                    read(&ram[before + 28 * which + 14 + 2 * k], v);
                    p.v[k] = static_cast<float>(v);
                }
                const Ball was = seen(p, size);
                if (was.seen) {
                    float round[16][2];
                    for (int c = 0; c < 16; c++) {
                        const Ball &end = c % 2 ? was : now;
                        const float turn = static_cast<float>(c / 2) * 3.14159265f / 4;
                        round[c][0] = end.x + std::cos(turn) * end.across;
                        round[c][1] = end.y + std::sin(turn) * end.up;
                    }
                    out.push_back(hitboxes::Outline(round, 16, HitBox::Strike));
                }
            }
        }
    }
}

} // namespace mare::beast
