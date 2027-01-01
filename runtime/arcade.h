// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE, from spelunkomp.
// What every game of the board offers in the same way, given the game's own facts (its names header): free play.
#pragma once

#include "../runtime/board.h"
#include "game.h"

namespace mare::arcade {

inline recomp::FeatureInfo FreePlayFeature() {
    return {"free_play", "Game", "Free play",
            "No coins needed: just press Start.",
            recomp::kFeatureEnhanced, {}};
}

// Keeps a credit in the game's counter (a byte of main RAM) once the game is running: the board's own code takes it
// at Start and it is there again for the next
inline void KeepCredit(Board &board, uint32_t creditsAddress, bool on) {
    // (not through the board's start-up: its memory check owns RAM then; every game is past it well before this)
    if (!on || !creditsAddress || board.frame < 1200) {
        return;
    }
    uint8_t &credits = board.ram[creditsAddress & (board.ram.size() - 1)];
    if (credits == 0) {
        credits = 1;
    }
}


} // namespace mare::arcade
