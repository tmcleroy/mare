// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp; from neogecomp's runtime/colour_parts.h.
//
// The color editor's parts of a character (colours::Description::parts): the body first, then other non-empty rows of the
// set (with the animation that shows each best, if known).
#pragma once

#include "colours.h"

#include <algorithm>
#include <vector>

namespace naomicomp::colours {

struct Use {
    int row, tiles = 0, animation = -2, most = 0;
};

inline std::vector<Description::Part> PartsOf(std::vector<Use> uses, uint64_t rows, Naomi &naomi, int character, int body = 0) {
    std::stable_sort(uses.begin(), uses.end(), [body](const Use &x, const Use &y) {
        return (x.row == body) != (y.row == body) ? x.row == body : x.tiles > y.tiles;
    });
    const Set game = GameSet(naomi, character, 0);
    std::vector<Description::Part> parts;
    for (const Use &use : uses) {
        const uint32_t *first = &game[static_cast<size_t>(use.row) * kInRow] + 1;
        const bool empty = !use.tiles && std::all_of(first, first + kInRow - 1, [&](uint32_t c) { return c == *first; });
        if ((rows >> use.row & 1) && !empty) {
            parts.push_back({static_cast<uint8_t>(use.row), static_cast<int16_t>(use.row == body ? -1 : use.animation)});
        }
    }
    return parts;
}

using Seen = std::vector<std::vector<Description::Part>>;
inline std::vector<Description::Part> PartsOf(const Seen &seen, uint64_t rows, Naomi &naomi, int character) {
    std::vector<Use> uses;
    for (int row = 0; row < kRows; row++) {
        uses.push_back({row});
    }
    int body = 0;
    if (character >= 0 && character < static_cast<int>(seen.size()) && !seen[static_cast<size_t>(character)].empty()) {
        body = seen[static_cast<size_t>(character)].front().row;
        int tiles = kRows;
        for (const Description::Part &p : seen[static_cast<size_t>(character)]) {
            uses[p.row].tiles = tiles--;
            uses[p.row].animation = p.animation;
        }
    }
    return PartsOf(std::move(uses), rows, naomi, character, body);
}

inline std::vector<Description::Part> DefaultParts(Naomi &naomi, int character) {
    std::vector<Use> uses;
    for (int row = 0; row < kRows; row++) {
        uses.push_back({row});
    }
    return PartsOf(std::move(uses), TheDescription().rows, naomi, character, 0);
}

} // namespace naomicomp::colours
