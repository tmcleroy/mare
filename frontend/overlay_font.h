// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE, from cps2recomp's port/smooth_text.h.
//
// The Display page's Overlay font (overlay_font): the letters of what the port writes over the game (the FPS counter,
// the training readouts, online play's lines), drawn at the overlay's own size: Retro, Jersey 10 in square dots each a
// whole number of pixels (the default), or Modern, Inter SemiBold; where Modern's would be too small to read, Retro's. Each
// letter has a dark outline. Used by both programs' overlays (frontend/hud.h, naomi/port/hud.cpp). Korean is in Gowun
// Dodum, as in the launcher, beside either.
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace port {

class OverlayFont {
public:
    OverlayFont();
    ~OverlayFont();
    // The letters from now on: Retro's (true) or Modern's
    void Retro(bool on);
    bool IsRetro() const;
    // For words on a panel of their own (menu_letters.h), not over the game: no dark edge round the letters, and Retro's
    // about as tall as asked, whole dots or not
    void OnPanel(bool on);
    // How tall a capital comes out, asked for `capital`
    float Capital(float capital) const;
    // A line's width in pixels, its capitals `capital` pixels tall (Retro's: the nearest whole number of dots, as
    // cps2recomp's)
    float Width(const std::string &text, float capital);
    // How tall such a line is drawn, from its capitals' tops to the bottom of a g, outline left out
    float Tall(float capital) const;
    // `text` with its capitals' tops at `y`, `capital` pixels tall, from `x`; `colour` red in the low byte, alpha in the
    // high. Onto `pixels` (`width` x `height`, red in the low byte, not premultiplied), each letter over what is there
    void Draw(uint32_t *pixels, int width, int height, float x, float y, float capital, uint32_t colour, const std::string &text);

private:
    struct Letter {
        int left = 0, top = 0, width = 0, height = 0; // (from the pen's place on the baseline)
        std::vector<uint8_t> ink, edge;
    };
    struct Font;
    float Em(float capital) const;
    float Advance(uint32_t code, float capital) const;
    const Letter &LetterOf(uint32_t code, float capital);
    // The font for capitals this tall, and where a letter comes from: that one, the Korean one or the other
    const Font &At(float capital) const;
    struct Glyph {
        const Font *font;
        int index;
        float em;
    };
    Glyph GlyphOf(uint32_t code, float capital) const;

    std::unique_ptr<Font> m_smooth, m_retro;
    mutable std::unique_ptr<Font> m_korean; // (made when first needed)
    Font *m_font;
    bool m_panel = false;
    std::map<std::pair<uint32_t, int>, Letter> m_letters; // (by letter and size, in quarters of a pixel)
    mutable std::recursive_mutex m_lock; // (NAOMI lays its readouts out on more than one thread: the shader's, a recording's)
};

// (each call whole: safe from any thread)
// The one both overlays draw with (the font chosen each frame, Retro(FeatureValue("overlay_font") == 0))
OverlayFont &TheOverlayFont();

} // namespace port
