// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#pragma once

namespace mare {

// A two-player game of a fighting game, as the game keeps it (the sets online are counted from it: frontend/first_to.h)
struct Versus {
    bool people = false;   // both players' fighters are played by people, as far as the game's memory says
    bool fighting = false; // a round is being fought
    bool known = false;    // the rounds are what the game keeps now (not between two of its screens, where it may hold anything there)
    int rounds[2] = {0, 0}; // the rounds each has won
};

} // namespace mare
