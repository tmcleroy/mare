// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE, from spelunkomp.
// The Overlay opacity's alphas, for what either program draws over or beside the picture (frontend/hud.h, the gadgets:
// frontend/gadget_panels.h, NAOMI's too)
#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

namespace port {

// The Overlay opacity (the feature "overlay_opacity", as cps2recomp's: Soft, Faint, High contrast): how solid the boxes
// behind the words are (`panel`), and the words and marks themselves (`ink`). Soft is how everything was drawn before
// the choice, so each alpha is taken as Soft's and made the choice's share of it
struct OverlayOpacity {
    uint8_t panel, ink;
};
constexpr OverlayOpacity kOverlayOpacity[] = {{112, 232}, {64, 190}, {220, 255}};
inline const OverlayOpacity &OverlayOpacityOf(int choice) {
    return kOverlayOpacity[std::clamp(choice, 0, 2)];
}
// (a colour's alpha, red in the low byte, as Soft's made `share` of `soft`'s, at most `most`)
inline uint32_t Faded(uint32_t colour, unsigned share, unsigned soft, unsigned most) {
    const unsigned a = std::min(most, (colour >> 24) * share / soft);
    return (colour & 0x00FFFFFFu) | (a << 24);
}
// A box behind words, a see-through one (kept under 255, so the words' pass below never takes it for words)
inline uint32_t PlateAlpha(uint32_t colour, const OverlayOpacity &o) {
    return Faded(colour, o.panel, 112, 254);
}
// Every pixel of a picture as the opacity has it: the solid ones (words, lines) the ink's, the see-through ones the
// panel's (`plates`: those are boxes; else they were made with PlateAlpha already, and only the solid are changed)
inline void FadePixels(std::vector<uint32_t> &pixels, const OverlayOpacity &o, bool plates) {
    if (o.panel == kOverlayOpacity[0].panel && o.ink == kOverlayOpacity[0].ink) {
        return; // (Soft: as drawn)
    }
    for (uint32_t &p : pixels) {
        const uint32_t a = p >> 24;
        if (a == 255) {
            p = Faded(p, o.ink, 232, 255);
        } else if (a && plates) {
            p = PlateAlpha(p, o);
        }
    }
}

} // namespace port
