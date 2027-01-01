// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE, from cps2recomp's port/smooth_text.cpp.
#include "overlay_font.h"

#include "../recomp-common/text.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include <zlib.h>

#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "../third_party/stb_truetype.h"

namespace port {

namespace {
    constexpr unsigned char kFont[] = {
#include "../third_party/inter_semibold.inc"
    };
    constexpr unsigned char kRetroFont[] = {
#include "../third_party/jersey10.inc"
    };
    constexpr unsigned char kKorean[] = { // (packed with zlib)
#include "../third_party/gowun_dodum_ks.inc"
    };
    // The Korean font, unpacked once, when a letter neither other font has is first asked for
    const unsigned char *Korean() {
        static const std::vector<unsigned char> font = [] {
            std::vector<unsigned char> to(1022412);
            uLongf size = static_cast<uLongf>(to.size());
            if (uncompress(to.data(), &size, kKorean, sizeof kKorean) != Z_OK || size != to.size()) {
                to.assign(16, 0); // (no font: its letters are question marks)
            }
            return to;
        }();
        return font.data();
    }
    constexpr float kRetroDots = 1400.0f / 75; // (its em, in its dots)
    constexpr float kReadable = 9;             // (Modern's capitals shorter than so many pixels cannot be read: Retro's there)
    constexpr float kHangul = 1.3f;            // (the Korean font's em, of a capital's height beside it)
} // namespace

struct OverlayFont::Font {
    stbtt_fontinfo info{};
    bool good = false;
    float capital = 0.7f; // (a capital's height, of the em)
    float below = 0.2f;   // (how far a g reaches under the baseline, of the em)
    float dots = 0;       // (the em, in dots each a whole number of pixels; 0 for smooth letters)

    Font(const unsigned char *data, float dots) : dots(dots) {
        good = stbtt_InitFont(&info, data, 0) != 0;
        int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        if (good && stbtt_GetCodepointBox(&info, 'H', &x0, &y0, &x1, &y1) && y1 > 0) {
            capital = static_cast<float>(y1) * stbtt_ScaleForMappingEmToPixels(&info, 1);
        }
        if (good && stbtt_GetCodepointBox(&info, 'g', &x0, &y0, &x1, &y1) && y0 < 0) {
            below = static_cast<float>(-y0) * stbtt_ScaleForMappingEmToPixels(&info, 1);
        }
    }
};

OverlayFont::OverlayFont()
    : m_smooth(std::make_unique<Font>(kFont, 0.0f)), m_retro(std::make_unique<Font>(kRetroFont, kRetroDots)), m_font(m_retro.get()) {}
OverlayFont::~OverlayFont() = default;

OverlayFont &TheOverlayFont() {
    static OverlayFont font;
    return font;
}

void OverlayFont::Retro(bool on) {
    const std::lock_guard<std::recursive_mutex> hold(m_lock);
    Font *font = on ? m_retro.get() : m_smooth.get();
    if (font != m_font) {
        m_font = font;
        m_letters.clear();
    }
}

bool OverlayFont::IsRetro() const {
    const std::lock_guard<std::recursive_mutex> hold(m_lock);
    return m_font == m_retro.get();
}

void OverlayFont::OnPanel(bool on) {
    const std::lock_guard<std::recursive_mutex> hold(m_lock);
    if (on != m_panel) {
        m_panel = on;
        m_letters.clear();
    }
}

const OverlayFont::Font &OverlayFont::At(float capital) const {
    return capital < kReadable ? *m_retro : *m_font;
}

float OverlayFont::Capital(float capital) const {
    const std::lock_guard<std::recursive_mutex> hold(m_lock);
    return At(capital).capital * Em(capital);
}

float OverlayFont::Em(float capital) const {
    const Font &font = At(capital);
    const float em = capital / font.capital;
    if (font.dots > 0) {
        const float whole = font.dots * std::max(1.0f, std::round(em / font.dots));
        // (on a panel, words laid out for a height: that one, its dots' edges soft, where whole dots are far from it; never
        // under a pixel a dot)
        if (!m_panel || em <= font.dots || std::abs(whole - em) < em * 0.15f) {
            return whole;
        }
    }
    return std::round(em * 4) / 4;
}

float OverlayFont::Tall(float capital) const {
    const std::lock_guard<std::recursive_mutex> hold(m_lock);
    const Font &font = At(capital);
    const float em = Em(capital);
    return std::round(font.capital * em) + std::ceil(font.below * em);
}

OverlayFont::Glyph OverlayFont::GlyphOf(uint32_t code, float capital) const {
    const Font &font = At(capital);
    const float em = Em(capital);
    const int wanted = static_cast<int>(code);
    if (const int own = stbtt_FindGlyphIndex(&font.info, wanted)) {
        return {&font, own, em};
    }
    if (recomp::text::Hangul(code)) {
        if (!m_korean) {
            m_korean = std::make_unique<Font>(Korean(), 0.0f);
        }
        if (const int korean = m_korean->good ? stbtt_FindGlyphIndex(&m_korean->info, wanted) : 0) {
            return {m_korean.get(), korean, std::round(font.capital * em * kHangul)};
        }
    }
    // (an arrow, Retro has none: Modern's)
    if (const int smooth = stbtt_FindGlyphIndex(&m_smooth->info, wanted)) {
        return {m_smooth.get(), smooth, font.capital * em / m_smooth->capital};
    }
    return {&font, stbtt_FindGlyphIndex(&font.info, '?'), em};
}

float OverlayFont::Advance(uint32_t code, float capital) const {
    const Glyph glyph = GlyphOf(code, capital);
    int advance = 0, bearing = 0;
    stbtt_GetGlyphHMetrics(&glyph.font->info, glyph.index, &advance, &bearing);
    return static_cast<float>(advance) * stbtt_ScaleForMappingEmToPixels(&glyph.font->info, glyph.em);
}

float OverlayFont::Width(const std::string &text, float capital) {
    const std::lock_guard<std::recursive_mutex> hold(m_lock);
    if (!m_font->good) {
        return 0;
    }
    float width = 0;
    for (size_t at = 0, bytes = 0; at < text.size(); at += bytes) {
        width += Advance(recomp::text::Decode(text.data() + at, text.size() - at, bytes), capital);
    }
    return std::ceil(width - 0.01f);
}

const OverlayFont::Letter &OverlayFont::LetterOf(uint32_t code, float capital) {
    const Font &main = At(capital);
    const float em = Em(capital);
    const auto [at, fresh] = m_letters.try_emplace({code, static_cast<int>(em * 4) * 2 + (main.dots > 0)});
    Letter &letter = at->second;
    if (!fresh) {
        return letter;
    }
    const Glyph glyph = GlyphOf(code, capital);
    const float scale = stbtt_ScaleForMappingEmToPixels(&glyph.font->info, glyph.em);
    int left = 0, top = 0, right = 0, bottom = 0;
    stbtt_GetGlyphBitmapBox(&glyph.font->info, glyph.index, scale, scale, &left, &top, &right, &bottom);
    const int width = right - left, height = bottom - top;
    if (m_korean && glyph.font == m_korean.get()) {
        top += std::max(1, static_cast<int>(std::lround(glyph.em * 0.06f))); // (its middle level with a capital's)
    }
    if (width <= 0 || height <= 0) {
        return letter; // (a space)
    }
    std::vector<uint8_t> ink(static_cast<size_t>(width) * height);
    stbtt_MakeGlyphBitmap(&glyph.font->info, ink.data(), width, height, width, scale, scale, glyph.index);
    if (m_korean && glyph.font == m_korean.get() && glyph.em < 24) {
        // (its strokes thinner than a pixel there: stronger, or they fade beside the other letters)
        for (uint8_t &dot : ink) {
            dot = static_cast<uint8_t>(std::min(255, dot * 17 / 10));
        }
    }
    // (the outline: the letter spread by a disc, or the retro ones' by a square, a dot wide)
    const bool square = main.dots > 0;
    const float spread = square ? std::max(2.0f, std::round(em / main.dots)) : std::max(1.5f, em * 0.125f);
    const int edge = static_cast<int>(std::ceil(spread + 0.5f));
    letter.left = left - edge;
    letter.top = top - edge;
    letter.width = width + 2 * edge;
    letter.height = height + 2 * edge;
    letter.ink.assign(static_cast<size_t>(letter.width) * letter.height, 0);
    letter.edge.assign(letter.ink.size(), 0);
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            const uint8_t dot = ink[static_cast<size_t>(y) * width + x];
            if (!dot) {
                continue;
            }
            letter.ink[static_cast<size_t>(y + edge) * letter.width + x + edge] = dot;
            if (m_panel) {
                continue;
            }
            for (int dy = -edge; dy <= edge; dy++) {
                for (int dx = -edge; dx <= edge; dx++) {
                    const float away = square ? static_cast<float>(std::max(std::abs(dx), std::abs(dy))) : std::sqrt(static_cast<float>(dx * dx + dy * dy));
                    const float near = std::clamp(spread + (square ? 1.0f : 0.5f) - away, 0.0f, 1.0f);
                    uint8_t &to = letter.edge[static_cast<size_t>(y + edge + dy) * letter.width + x + edge + dx];
                    to = std::max(to, static_cast<uint8_t>(static_cast<float>(dot) * near));
                }
            }
        }
    }
    return letter;
}

void OverlayFont::Draw(uint32_t *pixels, int width, int height, float x, float y, float capital, uint32_t colour, const std::string &text) {
    const std::lock_guard<std::recursive_mutex> hold(m_lock);
    if (!m_font->good || text.empty()) {
        return;
    }
    const uint32_t r = colour & 0xFF, g = (colour >> 8) & 0xFF, b = (colour >> 16) & 0xFF, alpha = colour >> 24;
    // (one letter's pixel `a` of 255 over what is there: what shows through lessened by as much)
    const auto over = [&](int px, int py, uint32_t cr, uint32_t cg, uint32_t cb, uint32_t a) {
        if (!a || px < 0 || py < 0 || px >= width || py >= height) {
            return;
        }
        uint32_t &to = pixels[static_cast<size_t>(py) * width + px];
        const uint32_t ta = to >> 24, outA = a + ta * (255 - a) / 255;
        if (!outA) {
            return;
        }
        const auto mix = [&](uint32_t c, int shift) { return (c * a + ((to >> shift) & 0xFF) * ta * (255 - a) / 255) / outA; };
        to = mix(cr, 0) | mix(cg, 8) << 8 | mix(cb, 16) << 16 | outA << 24;
    };
    const float base = std::round(y + At(capital).capital * Em(capital));
    for (const bool ink : {false, true}) { // (all the outlines, then the letters over them)
        if (!ink && m_panel) {
            continue;
        }
        float pen = x;
        for (size_t at = 0, bytes = 0; at < text.size(); at += bytes) {
            const uint32_t code = recomp::text::Decode(text.data() + at, text.size() - at, bytes);
            const Letter &letter = LetterOf(code, capital);
            const std::vector<uint8_t> &from = ink ? letter.ink : letter.edge;
            const int x0 = static_cast<int>(std::lround(pen)) + letter.left, y0 = static_cast<int>(base) + letter.top;
            for (int ly = 0; ly < letter.height; ly++) {
                for (int lx = 0; lx < letter.width; lx++) {
                    const uint32_t a = static_cast<uint32_t>(from[static_cast<size_t>(ly) * letter.width + lx]) * alpha / 255;
                    if (ink) {
                        over(x0 + lx, y0 + ly, r, g, b, a);
                    } else {
                        over(x0 + lx, y0 + ly, 0, 0, 0, a);
                    }
                }
            }
            pen += Advance(code, capital);
        }
    }
}

} // namespace port
