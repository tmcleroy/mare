// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Free play, for the boards whose games keep their credits in RAM (game.cfg's `credits`): Start with no credit puts the
// coins in too, through the cabinet's own coin switch, and is pressed again until the game takes it.
#pragma once

#include "inputs.h"

#include <cstdint>

namespace mare {

// (plain data: a part of a board's state)
struct FreeStart {
    uint32_t held = 0;    // the Starts held in the frame before
    uint32_t starts = 0;  // the Starts being seen to (0: none)
    uint32_t presses = 0; // what is pressed for them in the frame to come
    int32_t frames = 0;   // since that Start was pressed
    int32_t coin = 0;     // of the coin going in: frames left
    int32_t start = 0;    // since the credit was there
    int32_t credits = 0;  // the frame before

    // After each frame, with the controls it had: what is pressed in the next one
    void Step(uint32_t system, bool on, int now, int cost) {
        // (a coin's switch is down for 5 frames and up for 15, which every game counts; a Start for 6 in 24. One pressed while a
        // demo plays only ends it in some games, so it is pressed again, and given up when no game begins)
        constexpr int kCoin = 20, kCoinDown = 5, kStart = 24, kStartDown = 6, kCoinsWithin = 600, kStartWithin = 300;
        const uint32_t down = system & (kSysStart1 | kSysStart2), pressed = down & ~held;
        if (!on) {
            *this = {};
            held = down;
            return;
        }
        presses = 0;
        held = down;
        if (pressed && !starts && now < cost) {
            starts = pressed;
            frames = coin = start = 0;
            credits = now;
        }
        if (starts) {
            frames++;
            if (start && now < credits) {
                starts = 0; // (taken: the game has begun)
            } else if (now >= cost && !coin) {
                presses = start % kStart < kStartDown ? starts : 0;
                if (++start > kStartWithin) {
                    starts = presses = 0;
                }
            } else if (frames > kCoinsWithin) {
                starts = 0;
            } else if (!start) {
                coin = coin ? coin - 1 : kCoin;
                presses = coin > kCoin - kCoinDown ? kSysCoin1 : 0u;
            }
        }
        credits = now;
    }
    // The cabinet's switches as the board is given them: free play's own in place of the player's Start, which may still be held
    uint32_t Switches(uint32_t system) const {
        return (starts ? system & ~static_cast<uint32_t>(kSysStart1 | kSysStart2) : system) | presses;
    }
};

} // namespace mare
