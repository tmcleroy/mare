// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
//
// What the game's features carry between frames outside the board's memory (training::Carried, dummy.h: the frames since a
// hit that a health refill waits for, and the like), given to a viewer of an online match: with the board's memory alone
// its refills would come at other times than the match's, and it would come apart from it
#pragma once

#include <cstdint>
#include <functional>
#include <vector>

namespace naomicomp::training {

struct CarriedLink {
    std::function<std::vector<uint8_t>(uint64_t frame)> take; // (all of it as it was before this frame; none: nothing carried)
    std::vector<uint8_t> given;                               // (a viewer's: what to start from at frame givenAt)
    uint64_t givenAt = ~uint64_t{0};
};
inline CarriedLink &TheCarried() {
    static CarriedLink link;
    return link;
}

} // namespace naomicomp::training
