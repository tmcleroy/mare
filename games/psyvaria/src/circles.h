// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Psyvariar, both units: what can hit what. The game keeps lists of circles, by kind, and each frame measures how far every
// one is from the middle of the ship: the ship is a point there. (Its larger circle only counts what it grazes, the BUZZ.)
#pragma once

#include "../../../runtime/practice.h"

#include <cmath>

namespace mare::psyvariar {

// `lists`: the first of the lists; `middle`: where in a circle's record its place is
inline void Circles(const Board &b, uint32_t lists, uint32_t middle, std::vector<HitBox> &out) {
    using practice::Get;
    constexpr uint32_t kList = 44, kRam = 0x3FFFFF;
    // (a list's record holds two chains; the ships' own is the second)
    struct Chain {
        uint32_t list, first;
        HitBox::Kind kind;
    };
    constexpr Chain kChains[] = {
        {2, 8, HitBox::Body}, {4, 8, HitBox::Bullet}, {0, 20, HitBox::Ship},
    };
    const auto half = [&](uint32_t at) { return static_cast<int16_t>(Get(b, at, 2)); };
    for (const Chain &chain : kChains) {
        uint32_t at = Get(b, lists + kList * chain.list + chain.first, 4);
        for (int n = 0; n < 1024 && at >> 24 == 0x80; n++, at = Get(b, at + 12, 4)) {
            at &= kRam;
            if (half(at + 6)) {
                continue; // (put aside)
            }
            // (the game's y runs down the upright picture, from its middle: the board's own picture lies on its side)
            const float x = 160.0f - static_cast<float>(half(at + middle + 2)), y = 120.0f + static_cast<float>(half(at + middle));
            const bool ship = chain.kind == HitBox::Ship;
            const float r = ship ? 0.5f : std::sqrt(static_cast<float>(Get(b, at + middle + 8, 4)));
            HitBox box{x - r, y - r, x + r, y + r, chain.kind};
            box.round = !ship;
            out.push_back(box);
        }
    }
}

constexpr unsigned kKinds = 1u << HitBox::Ship | 1u << HitBox::Bullet | 1u << HitBox::Body;
constexpr int kPictureLag = 2; // (measured: the circles of two frames ago are on the picture's bullets)

} // namespace mare::psyvariar
