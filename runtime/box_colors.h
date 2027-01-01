// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// The colors the shooters' Hit boxes page offers, and a row's choices made of them: a kind's own color first, the
// others, and Hidden last. One list for every board: runtime/hit_boxes.h (ZN, ST-V, Model 2) and naomi/runtime/box_rows.h
// (NAOMI). Nothing else is included here, as the two have a recomp-common each.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace mare::hitboxes {

// (red in the low byte, no alpha)
struct Colour {
    const char *name;
    uint32_t rgb;
};
inline const std::vector<Colour> &Palette() {
    static const std::vector<Colour> palette = {
        {"Yellow", 0x00FFFF}, {"Red", 0x2020FF}, {"Pink", 0xFF40FF}, {"Orange", 0x0090FF}, {"Green", 0x40FF40},
        {"Cyan", 0xFFFF20},   {"Blue", 0xFF6030}, {"Purple", 0xFF40A0}, {"White", 0xFFFFFF},
    };
    return palette;
}

// `own`: a place in Palette, or -1 for a kind whose own color is none of them (called `ownName`), which then has them all after it
inline std::vector<std::string> Choices(int own, const char *ownName = "") {
    std::vector<std::string> choices{own < 0 ? ownName : Palette()[static_cast<size_t>(own)].name};
    for (size_t i = 0; i < Palette().size(); i++) {
        if (static_cast<int>(i) != own) {
            choices.push_back(Palette()[i].name);
        }
    }
    choices.push_back("Hidden");
    return choices;
}

// The color a choice of those stands for: a place in Palette, or -1 where it is the kind's own (the first choice) or Hidden
inline bool IsHidden(int own, int choice) {
    return choice >= static_cast<int>(Palette().size()) + (own < 0 ? 1 : 0);
}
inline int Chosen(int own, int choice) {
    if (choice <= 0 || IsHidden(own, choice)) {
        return -1;
    }
    return own >= 0 && choice > own ? choice : choice - 1;
}

} // namespace mare::hitboxes
