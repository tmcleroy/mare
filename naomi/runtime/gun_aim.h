// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// A light gun online (games/hotd2, games/lupinsho): a player's controls online are 16 bits a frame, so where a gun points goes as a
// move a frame in the bits a light-gun game has no use for, and each side makes the guns of them. The sight (JvsInputs::aim)
// is kept in the board's state (mie.inputs), so saved states and rollback have it, and the arithmetic is integers only,
// the same on every system. The sending side moves its sight toward where its player points, as far as one move
// goes (a move's sizes grow quickly: the screen across in a few frames, a pixel at a time near the target); the
// trigger pulled off the screen is sent as a reload, and at the world past the board's picture (widescreen) not at all.
//
//   0x4000           the frame carries a move (online, from a light-gun game's port)
//   0x2000           across: to the left
//   0x1000 0x0800 0x0400 0x0080   across: the size's number (kSizes), its high bit first
//   0x0040           down: up
//   0x0020 0x0010 0x0008 0x0004   down: the size's number
//
// (0x0001 and 0x0002 are online play's coin and Reset game: port/bindings.h. A gun game reads Start, the trigger
// 0x0200 and reload 0x0100 only)
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdlib>

namespace naomicomp::gun_aim {

constexpr uint16_t kMove = 0x4000;
constexpr uint16_t kBits = 0x4000 | 0x2000 | 0x1000 | 0x0800 | 0x0400 | 0x0080 | 0x0040 | 0x0020 | 0x0010 | 0x0008 | 0x0004;
constexpr int kWidth = 640, kHeight = 480;
constexpr int kSizes[16] = {0, 1, 2, 3, 4, 6, 8, 11, 16, 22, 32, 45, 64, 90, 128, 181};

namespace detail {
    constexpr uint16_t kAcrossSign = 0x2000, kDownSign = 0x0040;
    constexpr uint16_t kAcross[4] = {0x1000, 0x0800, 0x0400, 0x0080};
    constexpr uint16_t kDown[4] = {0x0020, 0x0010, 0x0008, 0x0004};

    // the largest size not past `d` (never overshooting), as its number
    inline int Size(int d) {
        const int a = std::abs(d);
        int n = 0;
        while (n + 1 < 16 && kSizes[n + 1] <= a) {
            n++;
        }
        return n;
    }
    inline uint16_t Put(int d, uint16_t sign, const uint16_t (&bits)[4]) {
        const int n = Size(d);
        uint16_t out = n && d < 0 ? sign : 0;
        for (int b = 0; b < 4; b++) {
            if (n >> (3 - b) & 1) {
                out |= bits[b];
            }
        }
        return out;
    }
    inline int Take(uint16_t controls, uint16_t sign, const uint16_t (&bits)[4]) {
        int n = 0;
        for (int b = 0; b < 4; b++) {
            n = n << 1 | ((controls & bits[b]) ? 1 : 0);
        }
        return (controls & sign) ? -kSizes[n] : kSizes[n];
    }
} // namespace detail

// The move from (x, y) toward (toX, toY), as bits (kMove with it)
inline uint16_t Move(int x, int y, int toX, int toY) {
    return static_cast<uint16_t>(kMove | detail::Put(toX - x, detail::kAcrossSign, detail::kAcross) |
                                 detail::Put(toY - y, detail::kDownSign, detail::kDown));
}

// The sight after a frame's controls (moved only when they carry a move), kept on the screen
inline void Apply(uint16_t controls, int16_t &x, int16_t &y) {
    if (!(controls & kMove)) {
        return;
    }
    const int nx = std::clamp(x + detail::Take(controls, detail::kAcrossSign, detail::kAcross), 0, kWidth - 1);
    const int ny = std::clamp(y + detail::Take(controls, detail::kDownSign, detail::kDown), 0, kHeight - 1);
    x = static_cast<int16_t>(nx);
    y = static_cast<int16_t>(ny);
}

} // namespace naomicomp::gun_aim
