// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#include "gpu.h"
#include "sharp.h"

#include <algorithm>
#include <cstdlib>

namespace mare::zn {
namespace {
int32_t Signed11(uint32_t v) {
    return static_cast<int32_t>(v << 21) >> 21;
}
constexpr int kDither[4][4] = {{-4, 0, -3, 1}, {2, -2, 3, -1}, {-3, 1, -4, 0}, {3, -1, 2, -2}};
} // namespace

Gpu::Gpu()
    : vram(1024 * 1024) {
    Reset();
}

void Gpu::Reset() {
    m_status = 0x14802000;
    m_page = 0;
    m_woven = false;
    m_field = false;
    m_shown = false;
    m_count = m_need = 0;
    m_uploading = m_downloading = m_poly = false;
    m_left = m_top = 0;
    m_right = m_bottom = 1023;
    m_offX = m_offY = 0;
    m_window = 0;
    m_uAnd = m_vAnd = 255;
    m_uOr = m_vOr = 0;
    m_flipX = m_flipY = m_setMask = m_checkMask = false;
    m_display = 0;
    m_horizontal = 0x260 | 0xC60 << 12;
    m_vertical = 0x10 | 0x100 << 10;
    m_latch = 0;
    m_cache.fill(0);
    m_clutHeld = ~0u;
}

int Gpu::DotDivider() const {
    if (m_status & 1u << 16) {
        return 7;
    }
    static constexpr int kDivider[4] = {10, 8, 5, 4};
    return kDivider[m_status >> 17 & 3];
}

uint32_t Gpu::Status(bool busy) const {
    uint32_t s = (m_status & ~0x9E002000u) | static_cast<uint32_t>(!m_field) << 13;
    if (m_old) {
        s = (s & ~0x9FFFu) | m_page;
    }
    if (!busy) {
        s |= 1u << 26;
    }
    if (m_downloading) {
        s |= 1u << 27;
    }
    if (!busy || m_uploading) {
        s |= 1u << 28;
    }
    static constexpr int kAsks[4] = {0, 28, 28, 27};
    const int direction = DmaDirection();
    if (direction && (s >> kAsks[direction] & 1)) {
        s |= 1u << 25;
    }
    if (OddLine()) {
        s |= 1u << 31;
    }
    return s;
}

void Gpu::Control(uint32_t word) {
    if (record) {
        record->push_back(1ull << 32 | word);
    }
    if (tape) {
        tape->Push(1ull << 32 | word);
    }
    switch (word >> 24 & 0x3F) {
    case 0x00:
        Reset();
        break;
    case 0x01:
        m_count = 0;
        m_uploading = m_downloading = m_poly = false;
        break;
    case 0x02:
        m_status &= ~(1u << 24);
        break;
    case 0x03:
        m_status = (m_status & ~(1u << 23)) | (word & 1) << 23;
        break;
    case 0x04:
        m_status = (m_status & ~(3u << 29)) | (word & 3) << 29;
        break;
    case 0x05:
        word = Row(word);
        if (countWrites || m_display != word) {
            shown++;
        }
        if (m_display != word) {
            pictures++;
        }
        m_display = word;
        break;
    case 0x06:
        m_horizontal = word & 0xFFFFFF;
        break;
    case 0x07:
        m_vertical = word & 0xFFFFF;
        break;
    case 0x08:
        m_status = (m_status & ~(0x7Fu << 16)) | (word & 0x3F) << 17 | (word >> 6 & 1) << 16;
        break;
    case 0x10:
        switch (word & 0xF) {
        case 2: m_latch = m_window; break;
        case 3: m_latch = static_cast<uint32_t>(m_left | m_top << RowShift()); break;
        case 4: m_latch = static_cast<uint32_t>(m_right | m_bottom << RowShift()); break;
        case 5: m_latch = (static_cast<uint32_t>(m_offX) & 0x7FF) | (static_cast<uint32_t>(m_offY) & 0x7FF) << (m_old ? 12 : 11); break;
        case 7: m_latch = m_old ? 1 : 2; break;
        case 8: m_latch = 0; break;
        default: break;
        }
        break;
    default:
        break;
    }
}

int Gpu::Length(uint32_t command) {
    const uint32_t op = command >> 24;
    switch (op >> 5) {
    case 1: { // polygons
        const int points = op & 8 ? 4 : 3;
        return 1 + points * (op & 4 ? 2 : 1) + (op & 0x10 ? points - 1 : 0);
    }
    case 2:
        return op & 0x10 ? 4 : 3;
    case 3:
        return 2 + (op & 4 ? 1 : 0) + ((op & 0x18) == 0 ? 1 : 0);
    case 4:
        return 4;
    case 5: case 6:
        return 3;
    default:
        return op == 0x02 ? 3 : 1;
    }
}

// ---- How long drawing takes, in 256ths of a system clock (33.8688 MHz).
// From a real console's times (JaCzekanski's ps1-tests, gpu/bandwidth/psx.log: screens of 320 x 240 drawn 400 times; which
// console isn't said): a pixel takes half a clock flat, three quarters blended, one textured, all a twentieth more than
// that; a line a little on top. A line of a textured shape takes 14 clocks for each piece of texture (8 bytes) that isn't in
// the 2 KB texture cache, if that is longer than its pixels take: the one rule that fits both of the log's textured times.
// Shaded pixels are taken to cost what textured ones do, and what a polygon costs to set up is an estimate: neither is in the
// log. The later chip (CXD8654Q: ZN-2, System 12, G-Net) is taken to do all of it at its CPU's 50 MHz, as that board's ROMs and
// film decoder are (zn.cpp's DrawCost), and polygons to be set up in 0.85 of the estimate, which is fitted to Street
// Fighter EX 2's opening beside footage of a real board; its demo fight and Ehrgeiz's rounds were not used for it (docs/ZN.md).
// The first chip (CXD8538Q: System 11) has the same 0.85: with more, Tekken, which stops the chip at each vertical blank, loses the end
// of its pictures, the life bars; on film a real board never does (docs/ZN.md).
// With an interlaced picture drawn as it is shown (E1's bit 10 clear) the chip leaves out the lines of the field on
// screen, half of them; here they are drawn, for a whole picture each frame, but not charged for.
namespace {
constexpr int64_t kClock = 256;
constexpr int64_t Clocks(double n) {
    return static_cast<int64_t>(n * 256);
}
constexpr int64_t kFlat = Clocks(0.527), kBlended = Clocks(0.79), kFull = Clocks(1.054), kLine = Clocks(2.3), kFetch = 14 * kClock;
} // namespace

// The older chip (System 11's CXD8538Q, with video memory of two ports). Its own times are published nowhere. These are what psx-spx
// (Martin Korth, "GPU Rendering Timings") measured on the consoles' older chip, the only other one with such memory: a shape is worked
// out while the one before is drawn, so it costs only what is over; what the texture cache lacks comes on top of drawing the pixels;
// a texture's clear pixels cost less (measured on rectangles, and taken to go for polygons too). One choice was made by a film of a
// real Tekken board, which draws all of every picture (docs/ZN.md): a piece of a texture takes the 8 clocks it does in theory, and not
// the 10 or 11 of that console, nor is a fiftieth added to everything: the notes put both down to its memory's refresh.
void Gpu::OldDraws(int64_t cost) {
    cost >>= HalfLines() ? 1 : 0;
    m_cost += cost;
    m_drawing += cost;
}

void Gpu::OldSetup(int64_t clocks) {
    m_cost += std::max<int64_t>(0, clocks * kClock - m_drawing);
    m_drawing = 0;
}

void Gpu::OldClut(const Mode &m) {
    const uint32_t clut = m.cy << 16 | m.cx << 4 | static_cast<uint32_t>(m.depth);
    if (m.textured && m.depth < 2 && clut != m_clutHeld) {
        m_clutHeld = clut;
        OldDraws((m.depth ? 256 : 16) * kClock);
    }
}

void Gpu::SpanCost(int64_t pixels, const Mode &m) {
    if (m_old) {
        const bool reads = m.blend || m_checkMask;
        const int64_t pairs = (pixels + 1) / 2;
        int64_t cost = m.rectangle ? 5 * kClock + pairs * Clocks(reads ? 3 : 1)
                                   : Clocks(reads ? 5.5 : 4.75) + pairs * Clocks((reads ? 3 : 1) * (m.textured || m.shaded ? 2 : 1));
        // (a texture's clear pixels are not written, nor what is under them read)
        cost -= m_clear * (m.rectangle ? Clocks(reads ? 1 : 0.25) : Clocks(reads ? 2 : 0.5));
        m_clear = 0;
        cost += m_misses * 8 * kClock;
        m_misses = 0;
        OldDraws(cost);
        return;
    }
    const int64_t draw = pixels * (m.textured || m.shaded ? kFull : m.blend ? kBlended : kFlat) + kLine;
    m_cost += std::max(draw, m_misses * kFetch) >> (HalfLines() ? 1 : 0);
    m_misses = 0;
}

std::vector<uint64_t> Gpu::Registers() const {
    constexpr uint64_t kControl = 1ull << 32;
    const auto xy = [this](int32_t x, int32_t y) { return static_cast<uint32_t>(x) | static_cast<uint32_t>(y) << RowShift(); };
    const uint32_t page = m_page | static_cast<uint32_t>(m_woven) << 13;
    return {
        kControl | 0x08000000 | (m_status >> 17 & 0x3F) | (m_status >> 16 & 1) << 6,
        kControl | 0x05000000 | xy(static_cast<int32_t>(m_display & 1023), static_cast<int32_t>(m_display >> 10)),
        kControl | 0x06000000 | m_horizontal,
        kControl | 0x07000000 | m_vertical,
        kControl | 0x03000000 | (m_status >> 23 & 1),
        m_old ? 0xE1000000 | page : 0xE1000000 | (m_status & 0x7FF) | (m_status >> 15 & 1) << 11 | static_cast<uint32_t>(m_flipX) << 12 | static_cast<uint32_t>(m_flipY) << 13,
        0xE2000000 | m_window,
        0xE3000000 | xy(m_left, m_top),
        0xE4000000 | xy(m_right, m_bottom),
        0xE5000000 | (static_cast<uint32_t>(m_offX) & 0x7FF) | (static_cast<uint32_t>(m_offY) & 0x7FF) << (m_old ? 12 : 11),
        0xE6000000 | static_cast<uint32_t>(m_setMask) | static_cast<uint32_t>(m_checkMask) << 1,
    };
}

void Gpu::Command(uint32_t word) {
    if (record) {
        record->push_back(word);
    }
    if (tape) {
        tape->Push(word);
    }
    if (m_uploading) {
        for (int i = 0; i < 2 && m_uploading; i++, word >>= 16) {
            const int x = (m_upX + m_upAt % m_upW) & 1023, y = (m_upY + m_upAt / m_upW) & m_rowMask;
            uint16_t &p = vram[static_cast<size_t>(y * 1024 + x)];
            if (!m_checkMask || !(p & 0x8000)) {
                p = static_cast<uint16_t>(word | (m_setMask ? 0x8000 : 0));
                if (sharp) {
                    SharpBlock(x, y, p);
                }
            }
            if (++m_upAt == m_upW * m_upH) {
                m_uploading = false;
                m_cache.fill(0);
                m_clutHeld = ~0u;
            }
        }
        return;
    }
    if (m_poly) {
        const uint32_t op = m_fifo[0];
        if ((word & 0xF000F000) == 0x50005000) {
            m_poly = false;
        } else if ((op >> 24 & 0x10) && !m_haveColour) {
            m_lineNext = word;
            m_haveColour = true;
        } else {
            const uint32_t colour = op >> 24 & 0x10 ? m_lineNext : m_lineColour;
            Line(m_lineAt, m_lineColour, word, colour, op);
            m_lineAt = word;
            m_lineColour = colour;
            m_haveColour = false;
        }
        return;
    }
    if (m_count == 0) {
        m_need = Length(word);
    }
    m_fifo[m_count++] = word;
    if (m_count == m_need) {
        m_count = 0;
        Execute();
    }
}

// The older chip has the page's row, how it blends and its depth each a bit or more higher up, and by bit 13 a texture woven of
// small tiles, so that what is near in it is near in memory
void Gpu::OldPage(uint32_t page) {
    m_page = page & 0x1FFF;
    m_woven = page >> 13 & 1;
    SetPage((page & 15) | (page >> 5 & 1) << 4 | (page >> 7 & 63) << 5 | (page >> 6 & 1) << 11);
}

void Gpu::SetPage(uint32_t page) {
    // Bits 0-8 are the page and how it blends, 9 dithering, 10 drawing on what is shown, 11 the page's lower half
    m_status = (m_status & ~0x87FFu) | (page & 0x7FF) | (page & 0x800) << 4;
}

void Gpu::PageMode(Mode &m) const {
    m.tx = (m_status & 15) << 6;
    m.ty = (m_status & 16) << 4 | (m_status & 0x8000) >> 6;
    m.abr = m_status >> 5 & 3;
    m.depth = m_status >> 7 & 3;
    m.woven = m_woven && m.depth < 2;
}

void Gpu::Execute() {
    const uint32_t c = m_fifo[0], op = c >> 24;
    if (!m_old && (op == 2 || (op >= 0x20 && op < 0xE0))) { // (what draws)
        m_cost += 10 * kClock;
    }
    switch (op >> 5) {
    case 1:
        Polygon();
        return;
    case 2: {
        const bool shaded = op & 0x10;
        const uint32_t end = m_fifo[shaded ? 3 : 2], colour = shaded ? m_fifo[2] : c;
        Line(m_fifo[1], c, end, colour, c);
        if (op & 8) {
            m_poly = true;
            m_haveColour = false;
            m_lineAt = end;
            m_lineColour = colour;
        }
        return;
    }
    case 3:
        Rectangle();
        return;
    case 4:
        Copy();
        return;
    case 5:
    case 6:
        m_upX = static_cast<int>(m_fifo[1] & 1023);
        m_upY = static_cast<int>(m_fifo[1] >> 16 & 1023);
        m_upW = static_cast<int>(((m_fifo[2] & 0xFFFF) - 1) & 1023) + 1;
        m_upH = static_cast<int>(((m_fifo[2] >> 16) - 1) & 1023) + 1;
        m_upAt = 0;
        (op >> 5 == 5 ? m_uploading : m_downloading) = true;
        return;
    default:
        break;
    }
    switch (op) {
    case 0x01:
        m_cache.fill(0);
        m_clutHeld = ~0u;
        break;
    case 0x02:
        Fill();
        break;
    case 0x1F:
        m_status |= 1u << 24;
        m_interrupt = true;
        break;
    case 0xE1:
        if (m_old) {
            OldPage(c);
            break;
        }
        SetPage(c & 0xFFF);
        m_flipX = c >> 12 & 1;
        m_flipY = c >> 13 & 1;
        break;
    case 0xE2:
        m_window = c & 0xFFFFF;
        m_uAnd = 255 & ~((c & 31) << 3);
        m_vAnd = 255 & ~((c >> 5 & 31) << 3);
        m_uOr = (c >> 10 & 31 & (c & 31)) << 3;
        m_vOr = (c >> 15 & 31 & (c >> 5 & 31)) << 3;
        break;
    case 0xE3:
        m_left = static_cast<int32_t>(c & 1023);
        m_top = static_cast<int32_t>(c >> RowShift() & 1023);
        break;
    case 0xE4:
        m_right = static_cast<int32_t>(c & 1023);
        m_bottom = static_cast<int32_t>(c >> RowShift() & 1023);
        break;
    case 0xE5:
        m_offX = Signed11(c);
        m_offY = Signed11(c >> (m_old ? 12 : 11));
        break;
    case 0xE6:
        m_setMask = c & 1;
        m_checkMask = c >> 1 & 1;
        m_status = (m_status & ~(3u << 11)) | (c & 3) << 11;
        break;
    default:
        break;
    }
}

Gpu::Vertex Gpu::Point(uint32_t xy) const {
    Vertex p;
    p.x = Signed11(xy) + m_offX;
    p.y = Signed11(xy >> 16) + m_offY;
    return p;
}

// Where in a page of the older chip's the texel at (u, v) is, if it is woven: as if at another place of one that is not. The same
// texel of a half word it stays
void Gpu::Weave(int depth, uint32_t &u, uint32_t &v) {
    const uint32_t atU = u, atV = v;
    if (depth == 0) {
        u = (atV & 15) << 4 | (atU & 15);
        v = (atV & 0xF0) | atU >> 4;
    } else {
        u = (atU & 16) << 3 | (atV & 7) << 4 | (atU & 15);
        v = (atV & 0xF8) | atU >> 5;
    }
}

uint16_t Gpu::Texel(const Mode &m, uint32_t u, uint32_t v) const {
    u = (u & m_uAnd) | m_uOr;
    v = (v & m_vAnd) | m_vOr;
    if (m.woven) {
        Weave(m.depth, u, v);
    }
    const size_t row = static_cast<size_t>((m.ty + v) & static_cast<uint32_t>(m_rowMask)) * 1024, clut = static_cast<size_t>(m.cy & m_rowMask) * 1024;
    switch (m.depth) {
    case 0: {
        const uint16_t w = vram[row + ((m.tx + u / 4) & 1023)];
        return vram[clut + ((m.cx + (w >> (u & 3) * 4 & 15)) & 1023)];
    }
    case 1: {
        const uint16_t w = vram[row + ((m.tx + u / 2) & 1023)];
        return vram[clut + ((m.cx + (w >> (u & 1) * 8 & 255)) & 1023)];
    }
    default:
        return vram[row + ((m.tx + u) & 1023)];
    }
}

// A pixel: colours are 0-255, 128 leaving a texture as it is
inline void Gpu::Plot(int32_t x, int32_t y, const Mode &m, int32_t r, int32_t g, int32_t b, uint32_t u, uint32_t v) {
    uint16_t &p = vram[static_cast<size_t>(y & m_rowMask) * 1024 + static_cast<size_t>(x)];
    if (m_checkMask && (p & 0x8000)) {
        return;
    }
    uint32_t mask = m_setMask ? 0x8000 : 0;
    bool blend = m.blend;
    if (m.textured) {
        const uint16_t t = Texel(m, u, v);
        if (t == 0) {
            return;
        }
        mask |= t & 0x8000;
        blend = blend && (t & 0x8000);
        if (m.raw) {
            r = (t & 31) << 3;
            g = (t >> 5 & 31) << 3;
            b = (t >> 10 & 31) << 3;
        } else {
            r = (t & 31) * r >> 4;
            g = (t >> 5 & 31) * g >> 4;
            b = (t >> 10 & 31) * b >> 4;
        }
    }
    if (m.dither) {
        const int d = kDither[y & 3][x & 3];
        r += d;
        g += d;
        b += d;
    }
    r = std::clamp(r, 0, 255) >> 3;
    g = std::clamp(g, 0, 255) >> 3;
    b = std::clamp(b, 0, 255) >> 3;
    if (blend) {
        const int32_t br = p & 31, bg = p >> 5 & 31, bb = p >> 10 & 31;
        switch (m.abr) {
        case 0:
            r = (br + r) >> 1;
            g = (bg + g) >> 1;
            b = (bb + b) >> 1;
            break;
        case 1:
            r = std::min(br + r, 31);
            g = std::min(bg + g, 31);
            b = std::min(bb + b, 31);
            break;
        case 2:
            r = std::max(br - r, 0);
            g = std::max(bg - g, 0);
            b = std::max(bb - b, 0);
            break;
        default:
            r = std::min(br + (r >> 2), 31);
            g = std::min(bg + (g >> 2), 31);
            b = std::min(bb + (b >> 2), 31);
            break;
        }
    }
    p = static_cast<uint16_t>(r | g << 5 | b << 10 | static_cast<int32_t>(mask));
}

// The texture cache: 256 pieces of 8 bytes, 64 lines of 4 (4 and 8 bits a pixel) or 32 of 8 (15 bits).
// A line of a shape, from `left` to before `right`: that and Plot for each pixel, made once for each way of drawing (kHow's bits),
// so that what is the same for the whole line is not asked at every pixel
template <int kHow>
void Gpu::Span(int32_t y, int32_t left, int32_t right, const Mode &m, const uint32_t (&start)[5], const uint32_t (&across)[5]) {
    constexpr bool kTextured = kHow & 1, kRaw = kHow & 2, kBlend = kHow & 4, kDithered = kHow & 8, kShaded = kHow & 16, kChecked = kHow & 32;
    constexpr int kDepth = kHow >> 6 > 2 ? (kHow >> 6) - 3 : kHow >> 6;
    constexpr bool kWoven = kHow >> 6 > 2;
    const uint32_t rows = static_cast<uint32_t>(m_rowMask), uAnd = m_uAnd, uOr = m_uOr, vAnd = m_vAnd, vOr = m_vOr;
    uint16_t *const memory = vram.data(), *const line = memory + static_cast<size_t>(static_cast<uint32_t>(y) & rows) * 1024;
    const uint16_t *const clut = memory + static_cast<size_t>(m.cy & rows) * 1024;
    const uint32_t set = m_setMask ? 0x8000 : 0;
    const int *const dither = kDither[y & 3];
    uint32_t red = start[0], green = start[1], blue = start[2], atU = start[3], atV = start[4], last = ~0u;
    for (int32_t x = left; x < right; x++) {
        int32_t r = static_cast<int32_t>(red >> 12 & 255), g = static_cast<int32_t>(green >> 12 & 255), b = static_cast<int32_t>(blue >> 12 & 255);
        uint32_t t = 0;
        if constexpr (kTextured) {
            uint32_t u = (atU >> 12 & 255 & uAnd) | uOr, v = (atV >> 12 & 255 & vAnd) | vOr;
            // (a woven texture's piece is held where it would be unwoven, so that pieces near in the texture don't push each other out:
            // not measured, but Tekken's pictures are drawn in time only so, and weaving would serve nothing otherwise)
            const uint32_t rowAsked = v + m.ty, pieceAsked = (m.tx + (u >> (2 - kDepth))) >> 2;
            if constexpr (kWoven) {
                Weave(kDepth, u, v);
            }
            v += m.ty;
            const uint32_t column = m.tx + (u >> (2 - kDepth));
            // (the cache: only when it is another piece than the pixel's before)
            const uint32_t piece = (column & 1023) >> 2, tag = (v & 1023) << 8 | piece | (kDepth < 2 ? 1u << 18 : 1u << 19);
            if (tag != last) {
                last = tag;
                uint32_t &held = m_cache[kDepth < 2 ? (rowAsked & 63) << 2 | (pieceAsked & 3) : (rowAsked & 31) << 3 | (pieceAsked & 7)];
                if (held != tag) {
                    held = tag;
                    m_misses++;
                }
            }
            t = memory[static_cast<size_t>(v & rows) * 1024 + (column & 1023)];
            if constexpr (kDepth == 0) {
                t = clut[(m.cx + (t >> (u & 3) * 4 & 15)) & 1023];
            } else if constexpr (kDepth == 1) {
                t = clut[(m.cx + (t >> (u & 1) * 8 & 255)) & 1023];
            }
            atU += across[3];
            atV += across[4];
        }
        if constexpr (kShaded) {
            red += across[0];
            green += across[1];
            blue += across[2];
        }
        uint16_t &p = line[x];
        if constexpr (kTextured) {
            if (t == 0) {
                m_clear++;
                continue;
            }
        }
        if constexpr (kChecked) {
            if (p & 0x8000) {
                continue;
            }
        }
        if constexpr (kTextured && kRaw) {
            if (!kBlend || !(t & 0x8000)) {
                p = static_cast<uint16_t>(t | set);
                continue;
            }
            r = static_cast<int32_t>(t & 31);
            g = static_cast<int32_t>(t >> 5 & 31);
            b = static_cast<int32_t>(t >> 10 & 31);
        } else {
            if constexpr (kTextured) {
                r = static_cast<int32_t>(t & 31) * r >> 4;
                g = static_cast<int32_t>(t >> 5 & 31) * g >> 4;
                b = static_cast<int32_t>(t >> 10 & 31) * b >> 4;
            }
            if constexpr (kDithered) {
                const int d = dither[x & 3];
                r = std::max(r + d, 0);
                g = std::max(g + d, 0);
                b = std::max(b + d, 0);
            }
            if constexpr (kTextured || kDithered) {
                r = std::min(r, 255);
                g = std::min(g, 255);
                b = std::min(b, 255);
            }
            r >>= 3;
            g >>= 3;
            b >>= 3;
        }
        if constexpr (kBlend) {
            if (!kTextured || (t & 0x8000)) {
                const int32_t br = p & 31, bg = p >> 5 & 31, bb = p >> 10 & 31;
                switch (m.abr) {
                case 0:
                    r = (br + r) >> 1;
                    g = (bg + g) >> 1;
                    b = (bb + b) >> 1;
                    break;
                case 1:
                    r = std::min(br + r, 31);
                    g = std::min(bg + g, 31);
                    b = std::min(bb + b, 31);
                    break;
                case 2:
                    r = std::max(br - r, 0);
                    g = std::max(bg - g, 0);
                    b = std::max(bb - b, 0);
                    break;
                default:
                    r = std::min(br + (r >> 2), 31);
                    g = std::min(bg + (g >> 2), 31);
                    b = std::min(bb + (b >> 2), 31);
                    break;
                }
            }
        }
        p = static_cast<uint16_t>(static_cast<uint32_t>(r | g << 5 | b << 10) | set | (t & 0x8000));
    }
}

template <int... kHow>
constexpr std::array<Gpu::SpanWay, sizeof...(kHow)> Gpu::SpanWays(std::integer_sequence<int, kHow...>) {
    return {&Gpu::Span<kHow>...};
}

Gpu::SpanWay Gpu::Way(const Mode &m) const {
    static constexpr auto kWays = SpanWays(std::make_integer_sequence<int, 320>());
    const int depth = m.textured ? std::min(m.depth, 2) + (m.woven ? 3 : 0) : 0;
    return kWays[static_cast<size_t>(m.textured | m.raw << 1 | m.blend << 2 | m.dither << 3 | m.shaded << 4 | m_checkMask << 5 | depth << 6)];
}

void Gpu::Polygon() {
    const uint32_t c = m_fifo[0], op = c >> 24;
    const int points = op & 8 ? 4 : 3;
    Mode m;
    m.textured = op & 4;
    m.shaded = op & 0x10;
    m.blend = op & 2;
    m.raw = m.textured && (op & 1);
    Vertex v[4];
    int at = 1;
    uint32_t colour = c;
    for (int i = 0; i < points; i++) {
        if (i && m.shaded) {
            colour = m_fifo[at++];
        }
        v[i] = Point(m_fifo[at++]);
        v[i].r = static_cast<int32_t>(colour & 255);
        v[i].g = static_cast<int32_t>(colour >> 8 & 255);
        v[i].b = static_cast<int32_t>(colour >> 16 & 255);
        if (m.textured) {
            const uint32_t t = m_fifo[at++];
            v[i].u = static_cast<int32_t>(t & 255);
            v[i].v = static_cast<int32_t>(t >> 8 & 255);
            if (i == 0) {
                Clut(m, t >> 16);
            } else if (i == 1) {
                if (m_old) {
                    OldPage((m_page & 0x1800) | (t >> 16 & 0x27FF));
                } else {
                    SetPage((m_status & 0x600) | (t >> 16 & 0x9FF));
                }
            }
        }
    }
    PageMode(m);
    m.dither = (m_status & 0x200) && !m.raw && (m.shaded || m.textured);
    const int setup = (m.textured ? 114 : 0) + (m.shaded ? 182 : 0) + 19;
    const int oldSetup = 10 + (m.textured ? 90 : 0) + (m.shaded ? 150 : 0);
    if (m_old) {
        OldSetup(oldSetup);
        OldClut(m);
    } else {
        m_cost += setup * kClock * (m_zn2 ? 17 : 20) / 20;
    }
    TextureEnds ends;
    const bool ended = sharp && m.textured && points == 4;
    if (ended) {
        for (const Vertex &p : v) {
            const int32_t at[2] = {p.u, p.v};
            for (int i = 0; i < 2; i++) {
                ends.first[i] = std::min(ends.first[i], at[i]);
                ends.last[i] = std::max(ends.last[i], at[i]);
            }
        }
        ends.looking = true;
        Triangle(v[0], v[1], v[2], m, &ends);
        Triangle(v[2], v[1], v[3], m, &ends);
        ends.looking = false;
    }
    Triangle(v[0], v[1], v[2], m, ended ? &ends : nullptr);
    if (points == 4) {
        if (m_old) {
            OldSetup(oldSetup);
        }
        Triangle(v[2], v[1], v[3], m, ended ? &ends : nullptr);
    }
}

// The chip's own arithmetic, as MiSTer's PlayStation core has it (gpu_poly.vhd), pixel for pixel: checked against that core
// by tools/reference/zn-gpu. The corners' order matters to the rounding.
void Gpu::Triangle(const Vertex &a, const Vertex &b, const Vertex &c, const Mode &m, TextureEnds *ends) {
    const Vertex *v[3] = {&a, &b, &c};
    static constexpr int kOrders[5][3] = {{0, 2, 1}, {1, 0, 2}, {1, 2, 0}, {2, 0, 1}, {2, 1, 0}};
    const Vertex *const given[3] = {&a, &b, &c};
    for (const auto &o : kOrders) { // (the first that fits: corners on one line are not left as they were)
        if (given[o[0]]->y <= given[o[1]]->y && given[o[1]]->y <= given[o[2]]->y) {
            for (int i = 0; i < 3; i++) {
                v[i] = given[o[i]];
            }
            break;
        }
    }
    const Vertex &v0 = *v[0], &v1 = *v[1], &v2 = *v[2];
    if (std::abs(v2.x - v0.x) > 1023 || std::abs(v2.x - v1.x) > 1023 || std::abs(v1.x - v0.x) > 1023 || v2.y - v0.y > 511 || v2.y == v0.y) {
        return;
    }
    const int64_t x10 = v1.x - v0.x, x21 = v2.x - v1.x, y10 = v1.y - v0.y, y21 = v2.y - v1.y;
    const int64_t area = x10 * y21 - x21 * y10;
    if (area == 0) {
        return;
    }
    if (sharp && !(ends && ends->looking)) {
        if (m.textured) {
            SharpReadsTexture(m, std::min({v0.u, v1.u, v2.u}), std::min({v0.v, v1.v, v2.v}), std::max({v0.u, v1.u, v2.u}), std::max({v0.v, v1.v, v2.v}));
        }
        SharpDrew(std::max(std::min({v0.x, v1.x, v2.x}), m_left), std::max(v0.y, m_top), std::min(std::max({v0.x, v1.x, v2.x}), m_right), std::min(v2.y, m_bottom));
    }
    // The corner the colours and the place in the texture are counted from: the leftmost
    int core = 0;
    bool upFromMiddle = false, upFromLast = false; // which end of its short edge each half is counted from
    if (v1.x <= v0.x) {
        core = 1;
        upFromMiddle = true;
        if (v2.x <= v1.x) {
            core = 2;
            upFromLast = true;
        }
    } else if (v2.x < v0.x) {
        core = 2;
        upFromMiddle = upFromLast = true;
    }
    // Each value: its change a pixel across and a line down, and what it is at 0,0, with 12 bits of fraction, in 32 bits
    struct Slope {
        uint32_t across = 0, down = 0, start = 0;
    } s[5];
    auto slope = [&](int n, int32_t Vertex::*f, bool varies) {
        s[n].start = static_cast<uint32_t>(v[core]->*f) << 12 | 0x800;
        if (varies) {
            const int64_t d10 = v1.*f - v0.*f, d21 = v2.*f - v1.*f;
            s[n].across = static_cast<uint32_t>((d10 * y21 - d21 * y10) * 4096 / area);
            s[n].down = static_cast<uint32_t>((d21 * x10 - d10 * x21) * 4096 / area);
            s[n].start -= s[n].across * static_cast<uint32_t>(v[core]->x) + s[n].down * static_cast<uint32_t>(v[core]->y);
        }
    };
    slope(0, &Vertex::r, m.shaded);
    slope(1, &Vertex::g, m.shaded);
    slope(2, &Vertex::b, m.shaded);
    slope(3, &Vertex::u, m.textured);
    slope(4, &Vertex::v, m.textured);
    // An edge: where it is on a line, with 32 bits of fraction, a hair under a pixel to the right; its step rounded away from 0
    struct Edge {
        int64_t from, step;
        int32_t y;
        int32_t At(int32_t line) const {
            return static_cast<int32_t>((from + step * (line - y)) >> 32);
        }
    };
    auto edge = [](const Vertex &from, const Vertex &to, const Vertex &counted) {
        const int64_t dy = to.y - from.y, dx = static_cast<int64_t>(to.x - from.x) * (1ll << 32);
        const int64_t step = dy == 0 ? 0 : (dx < 0 ? dx - (dy - 1) : dx > 0 ? dx + (dy - 1) : 0) / dy;
        return Edge{(static_cast<int64_t>(counted.x) + 1) * (1ll << 32) - 2048, step, counted.y};
    };
    const Edge along = edge(v0, v2, v0), upper = edge(v0, v1, upFromMiddle ? v1 : v0), lower = edge(v1, v2, upFromLast ? v2 : v1);
    const bool middleRight = y10 == 0 ? x10 > 0 : upper.step > along.step;
    const int32_t top = std::max(v0.y, m_top), bottom = std::min(v2.y, m_bottom + 1);
    if (ends && ends->looking) { // (what of the texture the board's pixels take, in the lines outside the drawing area too)
        for (int32_t y = v0.y; y < v2.y; y++) {
            const int32_t x0 = along.At(y), x1 = (y < v1.y ? upper : lower).At(y), left = middleRight ? x0 : x1, right = middleRight ? x1 : x0;
            for (int i = 0; i < 2 && left < right; i++) {
                const Slope &t = s[3 + i];
                const uint32_t from = t.start + t.across * static_cast<uint32_t>(left) + t.down * static_cast<uint32_t>(y);
                const int32_t one = static_cast<int32_t>(from) >> 12, other = static_cast<int32_t>(from + t.across * static_cast<uint32_t>(right - left - 1)) >> 12;
                ends->low[i] = std::min({ends->low[i], one, other});
                ends->high[i] = std::max({ends->high[i], one, other});
            }
        }
        return;
    }
    if (sharp) {
        int32_t least[2] = {std::min({v0.u, v1.u, v2.u}), std::min({v0.v, v1.v, v2.v})}, most[2] = {std::max({v0.u, v1.u, v2.u}), std::max({v0.v, v1.v, v2.v})};
        for (int i = 0; ends && i < 2; i++) {
            if (ends->low[i] <= ends->high[i] && ends->last[i] - ends->first[i] > 1) {
                most[i] = ends->high[i] < ends->last[i] ? std::min(most[i], ends->last[i] - 1) : most[i];
                least[i] = std::min(ends->low[i] > ends->first[i] ? std::max(least[i], ends->first[i] + 1) : least[i], most[i]);
            }
        }
        SharpTriangle(v0, v1, v2, m, least, most);
    }
    if (m_old) {
        OldDraws((v2.y - v0.y) * kClock); // (every line, the ones outside too)
    }
    const SpanWay way = Way(m);
    const uint32_t across[5] = {s[0].across, s[1].across, s[2].across, s[3].across, s[4].across};
    for (int32_t y = top; y < bottom; y++) {
        if (SharpOther(y)) {
            continue;
        }
        const int32_t x0 = along.At(y), x1 = (y < v1.y ? upper : lower).At(y);
        const int32_t left = std::max(middleRight ? x0 : x1, m_left), right = std::min(middleRight ? x1 : x0, m_right + 1);
        if (left >= right) {
            continue;
        }
        uint32_t at[5];
        for (int i = 0; i < 5; i++) {
            at[i] = s[i].start + s[i].across * static_cast<uint32_t>(left) + s[i].down * static_cast<uint32_t>(y);
        }
        (this->*way)(y, left, right, m, at, across);
        SpanCost(right - left, m);
    }
}

void Gpu::Rectangle() {
    const uint32_t c = m_fifo[0], op = c >> 24;
    Mode m;
    m.textured = op & 4;
    m.blend = op & 2;
    m.raw = m.textured && (op & 1);
    PageMode(m);
    const Vertex at = Point(m_fifo[1]);
    int next = 2;
    uint32_t u0 = 0, v0 = 0;
    if (m.textured) {
        const uint32_t t = m_fifo[next++];
        u0 = t & 255;
        v0 = t >> 8 & 255;
        Clut(m, t >> 16);
    }
    static constexpr int kSize[4] = {0, 1, 8, 16};
    int w = kSize[op >> 3 & 3], h = w;
    if (!w) {
        w = static_cast<int>(m_fifo[next] & 1023);
        h = static_cast<int>(m_fifo[next] >> 16 & 511);
    }
    const uint32_t du = m_flipX ? ~0u : 1, dv = m_flipY ? ~0u : 1;
    const int32_t left = std::max(at.x, m_left), right = std::min(at.x + w, m_right + 1);
    const int32_t top = std::max(at.y, m_top), bottom = std::min(at.y + h, m_bottom + 1);
    if (m_old) {
        m.rectangle = true;
        m_drawing = 0;
        OldClut(m);
        OldDraws(h * kClock);
    }
    const SpanWay way = Way(m);
    const uint32_t across[5] = {0, 0, 0, du << 12, 0};
    if (sharp && left < right && top < bottom) {
        if (m.textured) {
            const int32_t u = static_cast<int32_t>(u0), v = static_cast<int32_t>(v0);
            SharpReadsTexture(m, m_flipX ? u - w + 1 : u, m_flipY ? v - h + 1 : v, m_flipX ? u : u + w - 1, m_flipY ? v : v + h - 1);
        }
        SharpDrew(left, top, right - 1, bottom - 1);
        if (sharp->list) {
            SharpRectangle(left, top, right, bottom, m, c, u0 + du * static_cast<uint32_t>(left - at.x), v0 + dv * static_cast<uint32_t>(top - at.y));
        }
    }
    for (int32_t y = top; y < bottom; y++) {
        if (SharpOther(y)) {
            continue;
        }
        const uint32_t v = v0 + dv * static_cast<uint32_t>(y - at.y);
        if (left >= right) {
            break;
        }
        const uint32_t first[5] = {(c & 255) << 12, (c >> 8 & 255) << 12, (c >> 16 & 255) << 12, (u0 + du * static_cast<uint32_t>(left - at.x)) << 12, v << 12};
        if (sharp && !sharp->list) {
            SharpRectangleRow(y, left, right, m, first, m_flipX);
        }
        (this->*way)(y, left, right, m, first, across);
        SpanCost(right - left, m);
    }
}

void Gpu::Line(uint32_t from, uint32_t fromColour, uint32_t to, uint32_t toColour, uint32_t command) {
    Vertex a = Point(from), b = Point(to);
    const int32_t dx = std::abs(b.x - a.x), dy = std::abs(b.y - a.y), steps = std::max(dx, dy);
    if (dx > 1023 || dy > 511) {
        return;
    }
    Mode m;
    m.blend = command >> 25 & 1;
    PageMode(m);
    m.dither = m_status & 0x200;
    uint32_t ca = fromColour, cb = toColour;
    if (a.x >= b.x && steps) {
        std::swap(a, b);
        std::swap(ca, cb);
    }
    // (places with 32 bits of fraction, their steps rounded away from 0; colours with 12: gpu_line.vhd)
    auto step = [steps](int64_t d) {
        const int64_t wide = d * (1ll << 32);
        return steps ? (d < 0 ? wide - (steps - 1) : wide + (steps - 1)) / steps : 0;
    };
    const int64_t half = 1ll << 31, dX = step(b.x - a.x), dY = step(b.y - a.y);
    int64_t atX = a.x * (1ll << 32) + half - 1024, atY = a.y * (1ll << 32) + half - (dY < 0 ? 1024 : 0);
    int32_t v[3], d[3];
    for (int i = 0; i < 3; i++) {
        const int32_t c0 = static_cast<int32_t>(ca >> (i * 8) & 255), c1 = static_cast<int32_t>(cb >> (i * 8) & 255);
        v[i] = c0 << 12 | 0x800;
        d[i] = steps ? (c1 - c0) * 4096 / steps : 0;
    }
    for (int32_t i = 0; i <= steps; i++) {
        const int32_t x = static_cast<int32_t>(atX >> 32), y = static_cast<int32_t>(atY >> 32);
        if (x >= m_left && x <= m_right && y >= m_top && y <= m_bottom) {
            if (sharp) {
                SharpPixel(x, y, m, v[0] >> 12, v[1] >> 12, v[2] >> 12);
                SharpDrew(x, y, x, y);
            }
            if (!SharpOther(y)) {
                Plot(x, y, m, v[0] >> 12, v[1] >> 12, v[2] >> 12, 0, 0);
            }
        }
        atX += dX;
        atY += dY;
        for (int n = 0; n < 3; n++) {
            v[n] += d[n];
        }
    }
    if (m_old) {
        OldSetup(command >> 28 & 1 ? 100 : 40);
        OldDraws((steps + 1) * (dy ? 2 : 1) * kClock + (m.blend ? 2 * (steps + 1) * kClock : 0) + (dy >= dx ? 5 * dy * kClock : 0));
    } else {
        m_cost += steps * kFull >> (HalfLines() ? 1 : 0); // (an estimate)
    }
}

void Gpu::Fill() {
    const uint32_t c = m_fifo[0];
    const uint16_t colour = static_cast<uint16_t>((c >> 3 & 31) | (c >> 11 & 31) << 5 | (c >> 19 & 31) << 10);
    const uint32_t x0 = m_fifo[1] & 0x3F0, y0 = m_fifo[1] >> 16 & 1023, w = ((m_fifo[2] & 1023) + 15) & ~15u, h = m_fifo[2] >> 16 & 1023;
    const uint32_t room = std::min(w, 1024 - x0);
    for (uint32_t y = 0; y < h; y++) {
        const uint32_t row = (y0 + y) & static_cast<uint32_t>(m_rowMask);
        if (sharp) {
            SharpDrew(static_cast<int32_t>(x0), static_cast<int32_t>(row), static_cast<int32_t>(x0 + room) - 1, static_cast<int32_t>(row));
            SharpDrew(0, static_cast<int32_t>(row), static_cast<int32_t>(w - room) - 1, static_cast<int32_t>(row));
            if (SharpOther(static_cast<int32_t>(row))) {
                continue;
            }
            if (sharp->list) {
                if (y == 0) {
                    sharp->list->Fill(x0, y0, room, h, SharpMemory::Wide(colour));
                    sharp->list->Fill(0, y0, w - room, h, SharpMemory::Wide(colour));
                }
            } else {
                SharpFill(static_cast<int32_t>(row), x0, w, colour);
            }
        }
        uint16_t *const line = &vram[static_cast<size_t>(row) * 1024];
        std::fill_n(line + x0, room, colour);
        std::fill_n(line, w - room, colour);
    }
    // (measured: 27.3 clocks a line of 320)
    if (m_old) {
        m_drawing = 0;
        OldDraws((w / 16 + 7) * h * kClock);
    } else {
        m_cost += (w * int64_t{17} + Clocks(6)) * h >> (HalfLines() ? 1 : 0);
    }
    m_cache.fill(0);
    m_clutHeld = ~0u;
}

void Gpu::Copy() {
    const uint32_t sx = m_fifo[1] & 1023, sy = m_fifo[1] >> 16 & 1023, tx = m_fifo[2] & 1023, ty = m_fifo[2] >> 16 & 1023;
    const uint32_t w = (((m_fifo[3] & 0xFFFF) - 1) & 1023) + 1, h = (((m_fifo[3] >> 16) - 1) & 1023) + 1;
    if (sharp && sharp->list) {
        SharpCopy(sx, sy, tx, ty, w, h);
    } else if (sharp) {
        SharpReads(static_cast<int32_t>(sx), static_cast<int32_t>(sy), static_cast<int32_t>(w), static_cast<int32_t>(h));
        if (m_checkMask) {
            SharpReads(static_cast<int32_t>(tx), static_cast<int32_t>(ty), static_cast<int32_t>(w), static_cast<int32_t>(h));
        }
        SharpCopy(sx, sy, tx, ty, w, h);
    }
    uint16_t line[1024];
    for (uint32_t y = 0; y < h; y++) {
        for (uint32_t x = 0; x < w; x++) {
            line[x] = vram[static_cast<size_t>((sy + y) & static_cast<uint32_t>(m_rowMask)) * 1024 + ((sx + x) & 1023)];
        }
        for (uint32_t x = 0; x < w; x++) {
            uint16_t &p = vram[static_cast<size_t>((ty + y) & static_cast<uint32_t>(m_rowMask)) * 1024 + ((tx + x) & 1023)];
            if (!m_checkMask || !(p & 0x8000)) {
                p = static_cast<uint16_t>(line[x] | (m_setMask ? 0x8000 : 0));
            }
        }
    }
    if (m_old) {
        m_drawing = 0;
        OldDraws((w * Clocks(m_checkMask ? 2.5 : 1.5) + Clocks(2.5)) * h);
    } else {
        m_cost += w * Clocks(1.341) * h; // (measured)
    }
    m_cache.fill(0);
    m_clutHeld = ~0u;
}

uint32_t Gpu::ReadData() {
    if (!m_downloading) {
        return m_latch;
    }
    uint32_t value = 0;
    for (int i = 0; i < 2 && m_downloading; i++) {
        const int x = (m_upX + m_upAt % m_upW) & 1023, y = (m_upY + m_upAt / m_upW) & m_rowMask;
        value |= static_cast<uint32_t>(vram[static_cast<size_t>(y * 1024 + x)]) << (i * 16);
        if (++m_upAt == m_upW * m_upH) {
            m_downloading = false;
        }
    }
    return value;
}

bool Gpu::DrawsOnScreen() const {
    static constexpr int kWidth[4] = {256, 320, 512, 640};
    const int width = m_status & 1u << 16 ? 368 : kWidth[m_status >> 17 & 3];
    const int height = (static_cast<int>(m_vertical >> 10 & 0x3FF) - static_cast<int>(m_vertical & 0x3FF)) * (Tall() ? 2 : 1);
    const int x = static_cast<int>(m_display & 1023), y = static_cast<int>(m_display >> 10 & 1023);
    return m_left < x + width && m_right >= x && m_top < y + height && m_bottom >= y;
}

Gpu::Shown Gpu::Where() const {
    static constexpr int kWidth[4] = {256, 320, 512, 640};
    const bool tall = m_status & 1u << 19, interlaced = m_status & 1u << 22, pal = m_status & 1u << 20;
    Shown s;
    s.width = m_status & 1u << 16 ? (m_status >> 17 & 1 ? 384 : 368) : kWidth[m_status >> 17 & 3];
    s.height = (pal ? 256 : 240) * (tall ? 2 : 1);
    s.on = !(m_status & 1u << 23);
    s.deep = m_status & 1u << 21;
    const int x1 = static_cast<int>(m_horizontal & 0xFFF), x2 = static_cast<int>(m_horizontal >> 12 & 0xFFF);
    const int y1 = static_cast<int>(m_vertical & 0x3FF), y2 = static_cast<int>(m_vertical >> 10 & 0x3FF);
    s.left = (x1 - (pal ? 0x27E : 0x260)) * s.width / 2560;
    s.columns = (x2 - x1) * s.width / 2560;
    s.top = (y1 - (pal ? 0x23 : 0x10)) * (tall ? 2 : 1);
    s.lines = (y2 - y1) * (interlaced && tall ? 2 : 1);
    s.fromX = m_display & 1023;
    s.fromY = m_display >> 10 & 1023;
    return s;
}

void Gpu::Show(std::vector<uint32_t> &pixels, int &width, int &height) const {
    const Shown s = Where();
    width = s.width;
    height = s.height;
    pixels.assign(static_cast<size_t>(width * height), 0xFF000000);
    if (!s.on) {
        return;
    }
    auto wide = [](uint32_t c) { return c << 3 | c >> 2; };
    for (int y = std::max(0, -s.top); y < s.lines && y + s.top < height; y++) {
        const uint16_t *row = &vram[static_cast<size_t>((s.fromY + static_cast<uint32_t>(y)) & static_cast<uint32_t>(m_rowMask)) * 1024];
        for (int x = std::max(0, -s.left); x < s.columns && x + s.left < width; x++) {
            uint32_t out;
            if (s.deep) {
                out = Deep(row, s.fromX, static_cast<uint32_t>(x));
            } else {
                const uint32_t p = row[(s.fromX + static_cast<uint32_t>(x)) & 1023];
                out = wide(p & 31) | wide(p >> 5 & 31) << 8 | wide(p >> 10 & 31) << 16;
            }
            pixels[static_cast<size_t>((y + s.top) * width + x + s.left)] = 0xFF000000 | out;
        }
    }
}

} // namespace mare::zn
