// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// A game's first picture, told from the black screens and "Now loading" before it: a picture is none yet while 98 % of
// it is the colour of its corner. The game's start is run unseen until then (main.cpp), and a preview's (preview_run.h).
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace naomicomp {

inline bool IsPicture(const std::vector<uint32_t> &pixels) {
    if (pixels.empty()) {
        return false;
    }
    // (one pixel in seven is enough, of any resolution; the alpha is left out)
    size_t looked = 0, same = 0;
    for (size_t i = 0; i < pixels.size(); i += 7) {
        looked++;
        same += ((pixels[i] ^ pixels[0]) & 0xFFFFFFu) == 0;
    }
    return same * 50 < looked * 49;
}

} // namespace naomicomp
