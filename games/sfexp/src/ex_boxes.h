// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The hit boxes of Arika's Street Fighter EX games (EX Plus and EX2 Plus are one program grown): what their own tests compare, read where
// those read it, at each game's addresses. Checked against the spheres the program itself had worked out, over 2,500 frames of each game: the
// same in all but some single frames at the start or end of a fall.
//
// Spheres. A fighter's are in seven groups, each off for some of a move's frames, and up to four more of the move's own; an attack's are up to
// six. Each hangs on one of the skeleton's bones. A projectile is one sphere, or two. (A throw is no such test.)
#pragma once

#include "../../../runtime/game.h"

#include <cstdint>
#include <cstring>
#include <vector>

namespace mare::ex {

// (RAM's addresses, without the segment's bits; the small ones are places in a player's record)
struct Places {
    uint32_t player1, playerSize;
    uint32_t bones, bone;     // the first bone's place in the world (nine 16-bit numbers, 4096 one; then where it is), and from one to the next
    uint32_t moveFrame, state, falls, fallsYet, cannotBeHit, spent;
    uint32_t groups;          // how many spheres each group has
    uint32_t bodies, attacks, extras; // each player's list of spheres, eight bytes each: bone, radius, place on the bone
    uint32_t camera;
    uint32_t projectiles, projectile; // four
    uint32_t projectileFlags, projectileRadius; // (its place in the record; 2: it can hit)
    uint32_t projectileSecond; // another sphere's place, its radius after it (0: none)
};

inline void HitBoxes(const Board &b, const Places &g, std::vector<HitBox> &out) {
    constexpr uint32_t kRam = 0x3FFFFF, kTurns = 20;
    constexpr uint32_t kFlags = 0x70, kMove = 0x58, kHits = 0x5C, kExtraOn = 0x60, kGroupOff = 0x64, kGroups = 7;
    constexpr float kFar = 800, kMiddleX = 256, kMiddleY = 128;
    const auto byte = [&](uint32_t at) -> uint32_t { return b.Ram()[at & kRam]; };
    const auto word = [&](uint32_t at) { return byte(at) | byte(at + 1) << 8 | byte(at + 2) << 16 | byte(at + 3) << 24; };
    const auto half = [&](uint32_t at) { return static_cast<float>(static_cast<int16_t>(byte(at) | byte(at + 1) << 8)); };
    const auto place = [&](uint32_t matrix, const float (&in)[3], float (&to)[3]) {
        for (uint32_t row = 0; row < 3; row++) {
            to[row] = static_cast<float>(static_cast<int32_t>(word(matrix + kTurns + 4 * row)));
            for (uint32_t i = 0; i < 3; i++) {
                to[row] += half(matrix + 6 * row + 2 * i) * in[i] / 4096;
            }
        }
    };
    const auto show = [&](const float (&at)[3], uint32_t radius, HitBox::Kind kind) {
        float seen[3];
        place(g.camera, at, seen);
        if (seen[2] < 1 || radius <= 1) { // (1: an attack's that is not tested)
            return;
        }
        // (the board's pixels are not square: the camera has what is upright 0.625 as high)
        const float scale = kFar / seen[2], x = kMiddleX + seen[0] * scale, y = kMiddleY + seen[1] * scale;
        const float across = static_cast<float>(radius) * scale, up = across * 0.625f;
        out.push_back({x - across, y - up, x + across, y + up, kind, true});
    };
    for (uint32_t n = 0; n < 2; n++) {
        const uint32_t player = g.player1 + g.playerSize * n, side = byte(player + kFlags) & 1, move = word(player + kMove);
        // The spheres a move's list has on in this frame, one bit each (each three bytes: from which frame, for how many, which)
        const auto on = [&](uint32_t which) {
            uint32_t list = word(player + which), bits = 0;
            const int frame = static_cast<int>(half(player + g.moveFrame));
            for (int i = 0; list >> 24 == 0x80 && i < 16 && byte(list) != 0xFF && frame >= static_cast<int>(byte(list)); i++, list += 3) {
                bits |= frame <= static_cast<int>(byte(list) + byte(list + 1)) ? byte(list + 2) : 0u;
            }
            return bits;
        };
        const auto sphere = [&](uint32_t lists, uint32_t i, HitBox::Kind kind) {
            const uint32_t at = word(lists + 4 * side) + 8 * i;
            const float local[3] = {half(at + 2), half(at + 4), half(at + 6)};
            float to[3];
            place(player + g.bones + g.bone * byte(at), local, to);
            show(to, byte(at + 1), kind);
        };
        // (the game sets cannotBeHit anew in each frame of a fall and takes it off after the test: what sets it is asked)
        const uint32_t state = byte(player + g.state), falls = byte(player + g.falls);
        const bool down = state == 26 || state == 27 || (state == 28 && falls >= 12 && falls < 64 && !byte(player + g.fallsYet));
        if (!down && !byte(player + g.cannotBeHit)) {
            uint32_t off = on(kGroupOff);
            off |= state < 32 && 0xFC73FFFFu >> state & 1 ? 0x18u : 0u; // (the arms: only in some of what it can be doing)
            for (uint32_t group = 0, first = 0; group < kGroups; group++) {
                const uint32_t count = byte(g.groups + group);
                for (uint32_t i = first; i < first + count && !(off >> group & 1); i++) {
                    sphere(g.bodies, i, HitBox::Hurt);
                }
                first += count;
            }
            for (uint32_t i = 0, extra = on(kExtraOn); i < 4 && move >> 24 == 0x80; i++) {
                if (extra >> i & 1) {
                    sphere(g.extras, byte(move + 9 + i), HitBox::Hurt);
                }
            }
        }
        if (!byte(player + g.spent) && move >> 24 == 0x80) {
            for (uint32_t i = 0, attack = on(kHits); i < 6; i++) {
                if (attack >> i & 1) {
                    sphere(g.attacks, byte(move + 3 + i), HitBox::Strike);
                }
            }
        }
    }
    for (uint32_t i = 0; i < 4; i++) {
        const uint32_t at = g.projectiles + g.projectile * i;
        if (!byte(at) || !(byte(at + g.projectileFlags) & 2)) {
            continue;
        }
        show({half(at + 18), half(at + 22), half(at + 26)}, byte(at + g.projectileRadius), HitBox::Strike);
        if (const uint32_t second = g.projectileSecond ? at + g.projectileSecond : 0) {
            show({half(second), half(second + 2), half(second + 4)}, byte(second + 6), HitBox::Strike);
        }
    }
}

} // namespace mare::ex
