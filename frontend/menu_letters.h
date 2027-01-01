// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// The in-game menu's letters: one of MARE's two fonts, as the launcher's Settings have it (Font: Retro, Jersey 10, the
// usual one; or Modern, Inter), handed to the game in RECOMP_MENU_FONT as the language is. A font of its own (overlay_font.h), so the
// overlay's row and this one never change each other, and with no edge round the letters: the menu has a panel behind
// them. An arcade monitor's picture (Menu::SetCompact) has them too, Retro's a pixel a dot; Modern's only where that picture is
// large enough to read them (Monitor). Used by both programs: include their own recomp-common's menu.h and text.h before this.
#pragma once

#include "overlay_font.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>

namespace port {

class MenuLetters : public recomp::MenuFont {
public:
    explicit MenuLetters(bool retro) {
        m_font.Retro(retro);
        m_font.OnPanel(true);
    }
    float Width(const char *s, float size) const override {
        return m_font.Width(s, size);
    }
    void Draw(uint32_t *pixels, int width, int height, float x, float y, float size, uint32_t color, const char *s) const override {
        // (Retro's capitals a little shorter or taller than asked: in the middle of where they were to be)
        const float down = std::round((size - m_font.Capital(size)) / 2);
        m_font.Draw(pixels, width, height, x, y + down, size, color, s);
    }
    // On an arcade monitor's picture, its pixels `u` of the board's: capitals ten of those
    const recomp::MenuFont *Monitor(float u) const override {
        static const MenuLetters retro(true);
        return u >= 2 ? this : &retro;
    }

private:
    mutable OverlayFont m_font;
};

// The one the menu, its button setup and the loading screen draw with
inline const recomp::MenuFont *TheMenuLetters() {
    static const char *const chosen = std::getenv("RECOMP_MENU_FONT");
    static const MenuLetters letters(!chosen || std::strcmp(chosen, "modern") != 0);
    return &letters;
}

} // namespace port
