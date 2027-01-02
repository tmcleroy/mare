// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The collision library of Success's games on this board, for their hit boxes: everything that can be hit or can hit is a
// "collider" in one of 32 lists, and the program tests a thing against the lists it asks for.
//   a list      8 bytes: its first link (then its last)
//   a link      +4 the next, +8 the collider
//   a collider  +0 in use (a byte), +1 how many shapes, +4 its shapes, +C its turn (16 bits a circle), +28 its owner's place:
//               x, y, -, scale, in 16.16, from the middle of the picture
//   a shape     12 bytes a point: +0 kind (0 a circle, 1 the corners of an outline), +1 how many points from this one on, +4 x, +6 y,
//               +8 a circle's radius; a corner's distance to the corner before it, and at +A the way there (16 bits a circle)
// Two circles touch when their middles are no further apart than their two radii together.
#pragma once

#include "../../runtime/game.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <vector>

namespace mare::stv {

class SuccessHits {
public:
    // `lists`: where the library keeps the address of its table of lists; `camera`: where the picture looks, added to the place of
    // everything that is drawn, x and y in 16.16 (0: the game has none)
    SuccessHits(const Board &board, uint32_t lists, uint32_t camera)
        : m_board(board), m_table(Word(lists, 4)), m_middleX(MARE_SCREEN_WIDTH / 2 + (camera ? Fixed(camera) : 0)),
          m_middleY(MARE_SCREEN_HEIGHT / 2 + (camera ? Fixed(camera + 4) : 0)) {}

    // The owner's place of each collider of a list, in use or not (a player's is always in the list while it is in the game)
    template <typename Do>
    void EachOwner(int list, Do what) const {
        EachCollider(list, [&](uint32_t collider) {
            if (const uint32_t owner = Word(collider + 0x28, 4); InRam(owner)) {
                what(owner);
            }
        });
    }

    void Add(int list, HitBox::Kind kind, std::vector<HitBox> &out) const {
        AddOf(list, kind, out, [](uint32_t) { return true; });
    }
    // (only of the owners `wanted` says yes to: a list can hold things of two kinds)
    template <typename Wanted>
    void AddOf(int list, HitBox::Kind kind, std::vector<HitBox> &out, Wanted wanted) const {
        EachCollider(list, [&](uint32_t collider) {
            const uint32_t owner = Word(collider + 0x28, 4);
            if (!Word(collider, 1) || !InRam(owner) || !wanted(owner)) {
                return;
            }
            const float scale = Fixed(owner + 0xC), turn = static_cast<float>(Word(collider + 0xC, 2)) * 6.2831853f / 65536;
            const float x0 = Fixed(owner) + m_middleX, y0 = Fixed(owner + 4) + m_middleY;
            uint32_t at = Word(collider + 4, 4);
            for (uint32_t shapes = Word(collider + 1, 1); shapes && shapes <= 32; shapes--) {
                const uint32_t points = Word(at, 1) ? Word(at + 1, 1) : 1;
                HitBox box{};
                box.kind = kind;
                for (uint32_t i = 0; i < points; i++, at += 12) {
                    const float x = Short(at + 4) * scale, y = Short(at + 6) * scale, r = points > 1 ? 0 : Short(at + 8) * scale;
                    const float cx = x0 + x * std::cos(turn) - y * std::sin(turn), cy = y0 + x * std::sin(turn) + y * std::cos(turn);
                    box.x0 = i ? std::min(box.x0, cx) : cx - r;
                    box.y0 = i ? std::min(box.y0, cy) : cy - r;
                    box.x1 = i ? std::max(box.x1, cx) : cx + r;
                    box.y1 = i ? std::max(box.y1, cy) : cy + r;
                    if (points > 1 && i < std::size(box.corner)) {
                        box.corner[i][0] = cx;
                        box.corner[i][1] = cy;
                        box.corners = static_cast<int>(i) + 1;
                    }
                }
                box.round = points == 1;
                out.push_back(box);
            }
        });
    }

private:
    static bool InRam(uint32_t at) {
        return at >> 20 == 0x060;
    }
    // (work RAM or the cartridge: the shapes are read where they lie)
    uint32_t Word(uint32_t at, uint32_t bytes) const {
        const uint8_t *p = m_board.m->Program(at, bytes);
        uint32_t v = 0;
        for (uint32_t i = 0; p && i < bytes; i++) {
            v = v << 8 | p[i];
        }
        return v;
    }
    float Fixed(uint32_t at) const {
        return static_cast<float>(static_cast<int32_t>(Word(at, 4))) / 65536;
    }
    float Short(uint32_t at) const {
        return static_cast<float>(static_cast<int16_t>(Word(at, 2)));
    }
    template <typename Do>
    void EachCollider(int list, Do what) const {
        if (!InRam(m_table)) {
            return;
        }
        uint32_t link = Word(m_table + 8 * static_cast<uint32_t>(list), 4);
        for (int most = 512; InRam(link) && most; most--, link = Word(link + 4, 4)) {
            if (const uint32_t collider = Word(link + 8, 4); InRam(collider)) {
                what(collider);
            }
        }
    }
    const Board &m_board;
    const uint32_t m_table;
    const float m_middleX, m_middleY;
};

} // namespace mare::stv
