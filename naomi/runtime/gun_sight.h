// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
//
// Which players' crosshairs are on show in a light-gun game: each from when its player aims or fires until three seconds
// after they last did, and none for a player who has not yet. For the drawing only: it reads where the guns point and changes
// nothing, and what it keeps is beside the board, in no saved state, replay or packet.
#pragma once

#include "frame_ring.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>

namespace naomicomp {

// Whether what moves each player's gun is a pad's gyro alone, as the port last read the controls (port/light_gun.h; online the
// other player's cannot be known, and is taken for one). Only for the crosshairs: it is no part of the board's state
inline bool (&GunsByGyro())[2] {
    static bool by[2] = {};
    return by;
}

class GunSights {
public:
    static constexpr int kShownFor = 180; // (frames: 3 seconds)
    // Aiming is a move of this many of the picture's 640 x 480 pixels within half a second. A stick a little past its dead
    // zone or a trembling mouse moves less, and does not keep the crosshair on show
    static constexpr int kMove = 3, kWithin = 30;
    // ... and by a pad's gyro, this many: a pad held in the hands is never quite still. One degree of turn is 10.6 pixels
    // (port/light_gun.h), so this is a turn of a degree and a half within half a second. (Chosen for hands that sway up to about a
    // degree in that time, which is assumed, not measured)
    static constexpr int kGyroMove = 16;

    // As each frame ends: where the guns point (JvsInputs::aim), whether each fires (or reloads), and whether each is moved by
    // a gyro (GunsByGyro)
    void Frame(uint64_t frame, const int16_t (&aim)[2][2], const bool (&fires)[2], const bool (&gyro)[2]) {
        m_before.Frame(frame, m_now); // (a frame run again starts from what the one before it left)
        for (int p = 0; p < 2; p++) {
            One &one = m_now.one[p];
            const int x = aim[p][0], y = aim[p][1];
            const int most = gyro[p] ? kGyroMove : kMove;
            const bool moved = one.known && (std::abs(x - one.x) >= most || std::abs(y - one.y) >= most);
            one.still = moved || fires[p] ? 0 : std::min(one.still + 1, kShownFor);
            if (!one.known || moved || ++one.age >= kWithin) {
                one.known = true;
                one.x = x, one.y = y;
                one.age = 0;
            }
        }
    }
    bool Shown(int player) const {
        return m_now.one[player].still < kShownFor;
    }

private:
    struct One {
        bool known = false;  // (x and y are: where it points as the game starts is no move)
        int x = 0, y = 0;    // where it pointed `age` frames ago
        int age = 0;
        int still = kShownFor; // frames since it last moved or fired
    };
    struct State {
        One one[2];
    } m_now;
    training::FrameRing<State> m_before;
};

} // namespace naomicomp
