// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#include "sharp.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include "sharp_list.inc"

namespace mare::zn {

// ---- The copy of the chip: each shape drawn larger (called by Gpu's own, after which the board's pixels are drawn too)

void Gpu::SharpBlock(int32_t x, int32_t y, uint16_t value) {
    if (sharp->list) {
        sharp->list->Block(x, y, SharpMemory::Wide(value));
        return;
    }
    SharpMemory &memory = *sharp->memory;
    if (!sharp->Mine(y)) {
        return;
    }
    const uint32_t wide = SharpMemory::Wide(value);
    for (int part = 0; part < memory.scale; part++) {
        std::fill_n(memory.Row(y, part) + x * memory.scale, memory.scale, wide);
    }
}

bool Gpu::SharpOther(int32_t y) const { return sharp && !sharp->Mine(y & m_rowMask); }

// A row's part filled, to the right edge and on from the left one
void Gpu::SharpFill(int32_t y, uint32_t x0, uint32_t w, uint16_t value) {
    SharpMemory &memory = *sharp->memory;
    const size_t scale = static_cast<size_t>(memory.scale), room = std::min(w, 1024 - x0);
    for (int part = 0; part < memory.scale; part++) {
        std::fill_n(memory.Row(y, part) + x0 * scale, room * scale, SharpMemory::Wide(value));
        std::fill_n(memory.Row(y, part), (w - room) * scale, SharpMemory::Wide(value));
    }
}

namespace {
uint16_t Columns(int32_t left, int32_t right) { // (the bits of `behind` from one column to another)
    return static_cast<uint16_t>((2u << (right >> 6)) - (1u << (left >> 6)));
}
} // namespace

// Drawn, each thread its rows: from `left`, `top` to `right`, `bottom`
void Gpu::SharpDrew(int32_t left, int32_t top, int32_t right, int32_t bottom) {
    if (sharp->list) {
        sharp->list->Dirty(left, top, right, bottom);
        return;
    }
    if (sharp->memory->threads == 1 || left > right || top > bottom) {
        return;
    }
    const uint16_t columns = Columns(std::clamp(left, 0, 1023), std::clamp(right, 0, 1023));
    for (int32_t band = top >> 3; band <= bottom >> 3; band++) {
        sharp->behind[static_cast<size_t>((band << 3 & m_rowMask) >> 3)] |= columns;
    }
}

// About to be read: what this chip is behind with there, it takes from the threads that drew it
void Gpu::SharpReads(int32_t x, int32_t y, int32_t w, int32_t h) {
    if (sharp->list) {
        sharp->list->Reads(*this, x, y, w, h);
        return;
    }
    if (sharp->memory->threads == 1) {
        return;
    }
    x &= 1023;
    const uint16_t columns = x + w > 1024 ? static_cast<uint16_t>(Columns(x, 1023) | Columns(0, (x + w - 1) & 1023)) : Columns(x, x + w - 1);
    const int32_t first = y >> 3, last = (y + h - 1) >> 3;
    const auto at = [&](int32_t band) { return static_cast<size_t>((band << 3 & m_rowMask) >> 3); };
    bool any = false;
    for (int32_t band = first; band <= last && !any; band++) {
        any = sharp->behind[at(band)] & columns;
    }
    if (!any) {
        return;
    }
    sharp->memory->Wait();
    for (int32_t band = first; band <= last; band++) {
        const uint32_t bits = sharp->behind[at(band)] & columns;
        const int32_t row = static_cast<int32_t>(at(band)) << 3;
        if (!bits || sharp->Mine(row)) {
            continue;
        }
        const std::vector<uint16_t> &theirs = sharp->memory->chips[at(band) % static_cast<size_t>(sharp->memory->threads)]->vram;
        for (int32_t line = row; line < row + 8; line++) {
            for (uint32_t column = 0; column < 16; column++) {
                if (bits >> column & 1) {
                    const size_t from = static_cast<size_t>(line) * 1024 + column * 64;
                    std::copy_n(&theirs[from], 64, &vram[from]);
                }
            }
        }
    }
    sharp->memory->Wait();
    for (int32_t band = first; band <= last; band++) {
        sharp->behind[at(band)] &= static_cast<uint16_t>(~columns);
    }
}

// ... a shape's texture, by its corners in it (a pixel more on each side, for the rounding), and its colours
void Gpu::SharpReadsTexture(const Mode &m, int32_t u0, int32_t v0, int32_t u1, int32_t v1) {
    const int depth = std::min(m.depth, 2);
    if (m.woven || m_uAnd != 255 || m_vAnd != 255 || u0 < 0 || v0 < 0 || u1 > 255 || v1 > 255) {
        u0 = v0 = 0;
        u1 = v1 = 255;
    }
    u0 = std::max(u0 - 1, 0) >> (2 - depth);
    u1 = std::min(u1 + 1, 255) >> (2 - depth);
    v0 = std::max(v0 - 1, 0);
    v1 = std::min(v1 + 1, 255);
    SharpReads(static_cast<int32_t>(m.tx) + u0, static_cast<int32_t>(m.ty) + v0, u1 - u0 + 1, v1 - v0 + 1);
    if (depth < 2) {
        SharpReads(static_cast<int32_t>(m.cx), static_cast<int32_t>(m.cy), depth ? 256 : 16, 1);
    }
}

// A row of a shape: from `left` to before `right`, in the larger pixels. The values have 16 bits of fraction
template <bool kTextured, bool kBlend, bool kShaded>
void Gpu::SharpSpan(uint32_t *line, int32_t left, int32_t right, const Mode &m, const int32_t (&start)[5], const int32_t (&across)[5], const int32_t (&least)[5], const int32_t (&most)[5]) {
    int32_t red = start[0], green = start[1], blue = start[2], u = start[3], v = start[4];
    const uint32_t set = m_setMask ? 1u << 24 : 0;
    const auto colour = [](int32_t c) { return std::clamp(c >> 16, 0, 255); };
    int32_t r = colour(red), g = colour(green), b = colour(blue);
    uint32_t lastAt = ~0u, t = 0;
    for (int32_t x = left; x < right; x++) {
        if constexpr (kShaded) {
            r = colour(red);
            g = colour(green);
            b = colour(blue);
            red += across[0];
            green += across[1];
            blue += across[2];
        }
        int32_t pr = r, pg = g, pb = b;
        bool blend = kBlend;
        uint32_t mask = set;
        if constexpr (kTextured) {
            const uint32_t tu = static_cast<uint32_t>(std::clamp(u, least[3], most[3]) >> 16) & 255, tv = static_cast<uint32_t>(std::clamp(v, least[4], most[4]) >> 16) & 255;
            u += across[3];
            v += across[4];
            if (const uint32_t at = tv << 8 | tu; at != lastAt) {
                lastAt = at;
                t = Texel(m, tu, tv);
            }
            if (!t) {
                continue;
            }
            mask |= (t & 0x8000) << 9;
            blend = blend && (t & 0x8000);
            const int32_t tr = static_cast<int32_t>(t & 31), tg = static_cast<int32_t>(t >> 5 & 31), tb = static_cast<int32_t>(t >> 10 & 31);
            pr = m.raw ? tr << 3 : std::min(tr * r >> 4, 255);
            pg = m.raw ? tg << 3 : std::min(tg * g >> 4, 255);
            pb = m.raw ? tb << 3 : std::min(tb * b >> 4, 255);
        }
        uint32_t &p = line[x];
        if (m_checkMask && (p & 1u << 24)) {
            continue;
        }
        if (blend) {
            const int32_t br = p & 255, bg = p >> 8 & 255, bb = p >> 16 & 255;
            switch (m.abr) {
            case 0:
                pr = (br + pr) >> 1;
                pg = (bg + pg) >> 1;
                pb = (bb + pb) >> 1;
                break;
            case 1:
                pr = std::min(br + pr, 255);
                pg = std::min(bg + pg, 255);
                pb = std::min(bb + pb, 255);
                break;
            case 2:
                pr = std::max(br - pr, 0);
                pg = std::max(bg - pg, 0);
                pb = std::max(bb - pb, 0);
                break;
            default:
                pr = std::min(br + (pr >> 2), 255);
                pg = std::min(bg + (pg >> 2), 255);
                pb = std::min(bb + (pb >> 2), 255);
                break;
            }
        }
        p = static_cast<uint32_t>(pr | pg << 8 | pb << 16) | mask;
    }
}

Gpu::SharpWay Gpu::SharpWayOf(const Mode &m) const {
    static constexpr SharpWay kWays[8] = {
        &Gpu::SharpSpan<false, false, false>, &Gpu::SharpSpan<true, false, false>, &Gpu::SharpSpan<false, true, false>, &Gpu::SharpSpan<true, true, false>,
        &Gpu::SharpSpan<false, false, true>,  &Gpu::SharpSpan<true, false, true>,  &Gpu::SharpSpan<false, true, true>,  &Gpu::SharpSpan<true, true, true>,
    };
    return kWays[m.textured | m.blend << 1 | m.shaded << 2];
}

// The corners in the chip's order (Triangle's), y rising. The same edges at `scale` times the size, by the same rule for which pixel is
// whose, so shapes side by side still meet; colours and texture taken at the middle of each small pixel, counted from the middle of
// the board's; of the texture, only the columns and rows from `first` to `last`
void Gpu::SharpTriangle(const Vertex &v0, const Vertex &v1, const Vertex &v2, const Mode &m, const int32_t (&first)[2], const int32_t (&last)[2]) {
    SharpMemory &memory = *sharp->memory;
    const int32_t scale = memory.scale;
    auto large = [scale](const Vertex &v) {
        Vertex l = v;
        l.x *= scale;
        l.y *= scale;
        return l;
    };
    const Vertex l0 = large(v0), l1 = large(v1), l2 = large(v2);
    const double x10 = v1.x - v0.x, x21 = v2.x - v1.x, y10 = v1.y - v0.y, y21 = v2.y - v1.y, area = x10 * y21 - x21 * y10;
    static constexpr int32_t Vertex::*kValues[5] = {&Vertex::r, &Vertex::g, &Vertex::b, &Vertex::u, &Vertex::v};
    double from[5], across[5], down[5];
    int32_t step[5], least[5], most[5];
    for (int i = 0; i < 5; i++) {
        const auto f = kValues[i];
        const double d10 = v1.*f - v0.*f, d21 = v2.*f - v1.*f;
        across[i] = (d10 * y21 - d21 * y10) / area;
        down[i] = (d21 * x10 - d10 * x21) / area;
        from[i] = v0.*f + 0.5 - across[i] * v0.x - down[i] * v0.y;
        step[i] = static_cast<int32_t>(std::lround(std::clamp(across[i] / scale, -32000.0, 32000.0) * 65536));
        least[i] = (i < 3 ? std::min({v0.*f, v1.*f, v2.*f}) : first[i - 3]) << 16;
        most[i] = (i < 3 ? std::max({v0.*f, v1.*f, v2.*f}) : last[i - 3]) << 16 | 0xFFFF;
    }
    // Use the same left edge and 16.16 starting values on both paths.
    // A rounded plane evaluated at an absolute screen position can move
    // an entire row to the next texel. Only pixels are shaded on the card.
    uint32_t *spans = nullptr;
    if (sharp->list) {
        auto &list = *sharp->list;
        const unsigned at = list.Shape(*this, m, std::max(m_left, std::min({v0.x, v1.x, v2.x})), std::max(m_top, v0.y),
                                       std::min(m_right + 1, std::max({v0.x, v1.x, v2.x})), std::min(m_bottom + 1, v2.y), true);
        if (!at) {
            return;
        }
        auto &d = list.data;
        for (auto delta : step) {
            d.push_back(static_cast<uint32_t>(delta));
        }
        for (int i : {3, 4}) {
            d.push_back(static_cast<uint32_t>(least[i]));
            d.push_back(static_cast<uint32_t>(most[i]));
        }
        const size_t offset = d.size();
        const int rows = std::min(v2.y, m_bottom + 1) - std::max(v0.y, m_top);
        d.resize(offset + static_cast<size_t>(rows * scale * 6));
        spans = d.data() + offset;
    }
    struct Edge {
        int64_t from, step;
        int32_t y;
        int32_t At(int32_t line) const { return static_cast<int32_t>((from + step * (line - y)) >> 32); }
    };
    auto edge = [](const Vertex &a, const Vertex &b) {
        const int64_t dy = b.y - a.y, dx = static_cast<int64_t>(b.x - a.x) * (1ll << 32);
        const int64_t each = dy == 0 ? 0 : (dx < 0 ? dx - (dy - 1) : dx > 0 ? dx + (dy - 1) : 0) / dy;
        return Edge{(static_cast<int64_t>(a.x) + 1) * (1ll << 32) - 2048, each, a.y};
    };
    const Edge along = edge(l0, l2), upper = edge(l0, l1), lower = edge(l1, l2);
    const bool middleRight = y10 == 0 ? x10 > 0 : upper.step > along.step;
    const SharpWay way = SharpWayOf(m);
    for (int32_t row = std::max(v0.y, m_top); row < std::min(v2.y, m_bottom + 1); row++) {
        const int32_t held = row & m_rowMask;
        if (!sharp->Mine(held)) {
            continue;
        }
        for (int part = 0; part < scale; part++) {
            const int32_t y = row * scale + part;
            const int32_t x0 = along.At(y), x1 = (y < l1.y ? upper : lower).At(y);
            const int32_t left = std::max(middleRight ? x0 : x1, m_left * scale), right = std::min(middleRight ? x1 : x0, (m_right + 1) * scale);
            uint32_t *span = spans;
            if (spans) {
                spans += 6;
            }
            if (left >= right) {
                continue;
            }
            const double atX = (left + 0.5) / scale - 0.5, atY = (y + 0.5) / scale - 0.5;
            int32_t start[5];
            for (int i = 0; i < 5; i++) {
                start[i] = static_cast<int32_t>(std::clamp((from[i] + across[i] * atX + down[i] * atY) * 65536, -2e9, 2e9));
            }
            if (span) {
                span[0] = static_cast<uint32_t>(left | (right << 16));
                memcpy(span + 1, start, sizeof start);
            } else {
                (this->*way)(memory.Row(held, part), left, right, m, start, step, least, most);
            }
        }
    }
}

// A row of a rectangle: the board's own pixels, larger. `first`: Span's, with 12 bits of fraction
void Gpu::SharpRectangleRow(int32_t y, int32_t left, int32_t right, const Mode &m, const uint32_t (&first)[5], bool flipped) {
    SharpMemory &memory = *sharp->memory;
    const int32_t scale = memory.scale, held = y & m_rowMask;
    if (!sharp->Mine(held)) {
        return;
    }
    int32_t start[5], step[5] = {}, least[5], most[5];
    for (int i = 0; i < 5; i++) {
        start[i] = static_cast<int32_t>(first[i] >> 12 & (i < 3 ? 255 : 0xFFFF)) << 16;
        least[i] = INT32_MIN;
        most[i] = INT32_MAX;
    }
    start[3] = static_cast<int32_t>((first[3] >> 12 & 255) + 1024) << 16; // (room to count down)
    step[3] = (flipped ? -65536 : 65536) / scale;
    if (flipped) {
        start[3] += 65535;
    }
    const SharpWay way = SharpWayOf(m);
    for (int part = 0; part < scale; part++) {
        (this->*way)(memory.Row(held, part), left * scale, right * scale, m, start, step, least, most);
    }
}

void Gpu::SharpPixel(int32_t x, int32_t y, const Mode &m, int32_t r, int32_t g, int32_t b) {
    if (sharp->list) {
        SharpRectangle(x, y, x + 1, y + 1, m, static_cast<uint32_t>((r & 255) | ((g & 255) << 8) | ((b & 255) << 16)), 0, 0);
        return;
    }
    const uint32_t first[5] = {static_cast<uint32_t>(r) << 12, static_cast<uint32_t>(g) << 12, static_cast<uint32_t>(b) << 12, 0, 0};
    SharpRectangleRow(y, x, x + 1, m, first, false);
}

void Gpu::SharpCopy(uint32_t sx, uint32_t sy, uint32_t tx, uint32_t ty, uint32_t w, uint32_t h) {
    if (sharp->list) {
        sharp->list->Copy(sx, sy, tx, ty, w, h, m_setMask | m_checkMask << 1);
        return;
    }
    // (from any thread's rows to any other's: all have drawn what came before, one does it, and all go on)
    SharpMemory &memory = *sharp->memory;
    memory.Wait();
    if (sharp->thread == 0) {
        const uint32_t scale = static_cast<uint32_t>(memory.scale), pitch = 1024 * scale, set = m_setMask ? 1u << 24 : 0;
        std::vector<uint32_t> line(static_cast<size_t>(w) * scale);
        for (uint32_t y = 0; y < h; y++) {
            for (uint32_t part = 0; part < scale; part++) {
                const uint32_t *const from = memory.Row(static_cast<int32_t>((sy + y) & static_cast<uint32_t>(m_rowMask)), static_cast<int>(part));
                uint32_t *const to = memory.Row(static_cast<int32_t>((ty + y) & static_cast<uint32_t>(m_rowMask)), static_cast<int>(part));
                for (uint32_t x = 0; x < w * scale; x++) {
                    line[x] = from[(sx * scale + x) % pitch];
                }
                for (uint32_t x = 0; x < w * scale; x++) {
                    uint32_t &p = to[(tx * scale + x) % pitch];
                    if (!m_checkMask || !(p & 1u << 24)) {
                        p = line[x] | set;
                    }
                }
            }
        }
    }
    memory.Wait();
}

// This copy made what the board is at `start`; where the pixels are others, they are the board's
void Gpu::SharpBegin(const Gpu &start) {
    SharpHand *const hand = sharp;
    for (int32_t y = 0; y <= m_rowMask; y++) {
        const uint16_t *const now = &start.vram[static_cast<size_t>(y) * 1024], *const was = &vram[static_cast<size_t>(y) * 1024];
        if (!hand->Mine(y) || std::equal(now, now + 1024, was)) {
            continue;
        }
        for (int32_t x = 0; x < 1024; x++) {
            if (now[x] != was[x]) {
                SharpBlock(x, y, now[x]);
            }
        }
    }
    *this = start;
    sharp = hand;
    sharp->behind.fill(0);
    record = nullptr;
}

void Gpu::SharpShow(const Gpu &now, std::vector<uint32_t> &pixels) const {
    SharpMemory &memory = *sharp->memory;
    const int scale = memory.scale;
    const Shown s = now.Where();
    const auto wide = [](uint32_t c) { return c << 3 | c >> 2; };
    for (int y = 0; y < s.height; y++) {
        // (the rows this chip has the board's pixels of; those with nothing of the memory in them by where they are)
        const int line = y - s.top;
        const bool shown = s.on && line >= 0 && line < s.lines;
        const int32_t held = static_cast<int32_t>((s.fromY + static_cast<uint32_t>(line)) & static_cast<uint32_t>(m_rowMask));
        if (!sharp->Mine(shown ? held : y)) {
            continue;
        }
        uint32_t *const out = &pixels[static_cast<size_t>(y * scale) * static_cast<size_t>(s.width * scale)];
        const size_t pitch = static_cast<size_t>(s.width * scale);
        std::fill_n(out, pitch * static_cast<size_t>(scale), 0xFF000000);
        if (!shown) {
            continue;
        }
        const uint16_t *const row = &now.vram[static_cast<size_t>(held) * 1024], *const mine = &vram[static_cast<size_t>(held) * 1024];
        for (int part = 0; part < scale; part++) {
            const uint32_t *const large = memory.Row(held, part);
            uint32_t *to = out + pitch * static_cast<size_t>(part);
            for (int x = std::max(0, -s.left); x < s.columns && x + s.left < s.width; x++) {
                uint32_t *const at = to + (x + s.left) * scale;
                if (s.deep) {
                    std::fill_n(at, scale, 0xFF000000 | Deep(row, s.fromX, static_cast<uint32_t>(x)));
                    continue;
                }
                const uint32_t column = (s.fromX + static_cast<uint32_t>(x)) & 1023;
                if (const uint32_t p = row[column]; p != mine[column]) {
                    std::fill_n(at, scale, 0xFF000000 | wide(p & 31) | wide(p >> 5 & 31) << 8 | wide(p >> 10 & 31) << 16);
                    continue;
                }
                for (int i = 0; i < scale; i++) {
                    const uint32_t p = large[column * static_cast<uint32_t>(scale) + static_cast<uint32_t>(i)] & 0xFFFFFF;
                    at[i] = 0xFF000000 | p | (p >> 5 & 0x070707);
                }
            }
        }
    }
}

// ---- The threads

SharpPicture::SharpPicture(int scale, int threads, SharpList *list) : m_list(list) {
    if (list) {
        threads = 1;
    }
    m_memory.scale = scale;
    m_memory.threads = std::max(1, threads);
    if (!list) {
        m_memory.pixels.assign(static_cast<size_t>(1024 * scale) * static_cast<size_t>(1024 * scale), 0);
    }
    m_memory.barrier = std::make_unique<std::barrier<>>(m_memory.threads);
    if (list && !getenv("MARE_SHARP_INLINE")) {
        m_follower = std::make_unique<SharpFollower>(m_memory, *list);
        return;
    }
    m_frames.resize(kFrames);
    for (Frame &f : m_frames) {
        f.start = std::make_unique<Gpu>();
    }
    for (int i = 0; i < m_memory.threads; i++) {
        m_chips.push_back(std::make_unique<Gpu>());
        m_chips.back()->sharp = new SharpHand{&m_memory, i, list, {}};
        m_memory.chips.push_back(m_chips.back().get());
    }
    for (int i = 1; i < m_memory.threads; i++) {
        m_threads.emplace_back([this, i] { Work(i); });
    }
}

SharpPicture::~SharpPicture() {
    {
        const std::lock_guard<std::mutex> hold(m_lock);
        m_end = true;
    }
    m_go.notify_all();
    for (std::thread &t : m_threads) {
        t.join();
    }
    for (auto &chip : m_chips) {
        delete chip->sharp;
    }
}

void SharpPicture::Begin(Gpu &gpu, bool ahead) {
    if (gpu.record) {
        return; // (a check's)
    }
    if (m_follower) {
        m_follower->Begin(gpu, ahead);
        return;
    }
    if (m_count == kFrames) {
        m_first = (m_first + 1) % kFrames;
        m_count--;
        m_frames[static_cast<size_t>(m_first)].from = Gpu::NewRun(); // (what is left out is not drawn: from this one's own beginning)
    }
    Frame &f = m_frames[static_cast<size_t>((m_first + m_count) % kFrames)];
    *f.start = gpu;
    f.words.clear();
    f.from = gpu.run;
    f.ahead = ahead;
    gpu.record = &f.words;
}

void SharpPicture::End(Gpu &gpu) {
    if (m_follower) {
        m_follower->End(gpu);
        return;
    }
    Frame &f = m_frames[static_cast<size_t>((m_first + m_count) % kFrames)];
    if (gpu.record == &f.words) {
        gpu.record = nullptr;
        f.to = gpu.run;
        m_count++;
    }
}

void SharpPicture::Leave(const Gpu &gpu) { m_leftAt = gpu.run; }

void SharpPicture::Back(const Gpu &gpu) {
    if (m_follower) {
        m_follower->Back(m_leftAt, gpu.run);
        return;
    }
    // (the same moment, by another number from here on)
    if (m_count && m_frames[static_cast<size_t>((m_first + m_count - 1) % kFrames)].ahead) {
        m_count--; // (never shown)
    }
    if (m_count) { // (the last one's end alone: the frames before it end where the next begins, by the number they had)
        Frame &f = m_frames[static_cast<size_t>((m_first + m_count - 1) % kFrames)];
        f.to = f.to == m_leftAt ? gpu.run : f.to;
    }
    m_at = !m_count && m_at == m_leftAt ? gpu.run : m_at; // (with frames still to be drawn, where the first of them began: not this moment)
}

namespace {
// (MARE_SHARP_LOG=FILE, a check's: a line for each larger picture, the size and a hash of the list it is drawn from)
void LogList(const SharpList &list) {
    static FILE *const log = getenv("MARE_SHARP_LOG") ? fopen(getenv("MARE_SHARP_LOG"), "w") : nullptr;
    if (!log) {
        return;
    }
    uint64_t h = 0xCBF29CE484222325;
    const auto add = [&](uint64_t v) { h = (h ^ v) * 0x100000001B3; };
    for (const uint32_t v : list.data) {
        add(v);
    }
    for (const auto &p : list.passes) {
        add(p.kind), add(p.offset), add(p.count);
    }
    add(list.fallback);
    fprintf(log, "%zu %zu %016llx\n", list.data.size(), list.passes.size(), static_cast<unsigned long long>(h));
}
} // namespace

// What of each frame kept is still to be drawn
void SharpPicture::Plan() {
    for (int i = 0; i < m_count; i++) {
        Frame &f = m_frames[static_cast<size_t>((m_first + i) % kFrames)];
        const size_t same = std::min(m_more.size(), f.words.size());
        f.starts = f.from != m_at || !std::equal(f.words.begin(), f.words.begin() + static_cast<ptrdiff_t>(same), m_more.begin());
        f.drawn = f.starts ? 0 : same;
        if (f.starts) {
            m_more.clear();
        }
        if (f.ahead) { // (the board will be put back to where it began)
            m_at = f.from;
            m_more.insert(m_more.end(), f.words.begin() + static_cast<ptrdiff_t>(m_more.size() < f.words.size() ? m_more.size() : f.words.size()), f.words.end());
        } else {
            m_at = f.to;
            m_more.erase(m_more.begin(), m_more.begin() + static_cast<ptrdiff_t>(std::min(m_more.size(), f.words.size())));
        }
    }
}

void SharpPicture::Show(const Gpu &now, std::vector<uint32_t> &pixels, int &width, int &height) {
    const Gpu::Shown s = now.Where();
    width = s.width * m_memory.scale;
    height = s.height * m_memory.scale;
    if (m_follower) {
        m_follower->Show(now);
        LogList(*m_list);
        return;
    }
    if (m_list) {
        m_list->Begin(m_memory.scale, now.Rows() - 1);
        if (!m_at) {
            m_list->Fill(0, 0, 1024, now.Rows(), 0);
        }
        Plan();
        m_now = &now;
        Turn(0);
        m_count = 0;
        LogList(*m_list);
        return;
    }
    pixels.resize(static_cast<size_t>(width) * static_cast<size_t>(height));
    Plan();
    {
        const std::lock_guard<std::mutex> hold(m_lock);
        m_now = &now;
        m_out = &pixels;
        m_left = m_memory.threads - 1;
        m_turn++;
    }
    m_go.notify_all();
    Turn(0);
    std::unique_lock<std::mutex> hold(m_lock);
    m_done.wait(hold, [this] { return m_left == 0; });
    m_count = 0;
}

void SharpPicture::Work(int thread) {
    uint64_t seen = 0;
    for (;;) {
        {
            std::unique_lock<std::mutex> hold(m_lock);
            m_go.wait(hold, [&] { return m_end || m_turn != seen; });
            if (m_end) {
                return;
            }
            seen = m_turn;
        }
        Turn(thread);
        {
            const std::lock_guard<std::mutex> hold(m_lock);
            m_left--;
        }
        m_done.notify_one();
    }
}

void SharpPicture::Turn(int thread) {
    Gpu &chip = *m_chips[static_cast<size_t>(thread)];
    for (int i = 0; i < m_count; i++) {
        const Frame &f = m_frames[static_cast<size_t>((m_first + i) % kFrames)];
        if (f.starts) {
            chip.SharpBegin(*f.start);
        }
        for (size_t n = f.drawn; n < f.words.size(); n++) {
            const uint64_t w = f.words[n];
            w >> 32 ? chip.Control(static_cast<uint32_t>(w)) : chip.Command(static_cast<uint32_t>(w));
        }
    }
    m_memory.Wait();
    if (m_list) {
        m_list->Finish(chip, *m_now);
    } else {
        chip.SharpShow(*m_now, *m_out);
    }
}

// ---- The copy that follows the board

SharpFollower::SharpFollower(SharpMemory &memory, SharpList &list) : m_memory(memory), m_list(list), m_chip(std::make_unique<Gpu>()) {
    m_chip->sharp = new SharpHand{&m_memory, 0, &m_list, {}};
    m_thread = std::thread([this] { Work(); });
}

SharpFollower::~SharpFollower() {
    {
        const std::lock_guard<std::mutex> hold(m_lock);
        m_events.clear();
        m_events.push_back({.what = Event::kEnd});
    }
    if (m_frame) { // (never: a frame is ended where it was begun)
        m_frame->ended.store(true, std::memory_order_release);
    }
    m_go.notify_all();
    m_thread.join();
    delete m_chip->sharp;
}

SharpFollower::Frame *SharpFollower::Free() {
    for (const auto &f : m_frames) {
        if (f->drawn.load(std::memory_order_acquire)) {
            return f.get();
        }
    }
    m_frames.push_back(std::make_unique<Frame>());
    return m_frames.back().get();
}

int SharpFollower::HeldFrames() const {
    return static_cast<int>(std::count_if(m_held.begin(), m_held.end(), [](const Event &e) { return e.what == Event::kFrame; }));
}

void SharpFollower::Send(const Event &event) {
    m_sent += event.what == Event::kFrame;
    {
        const std::lock_guard<std::mutex> hold(m_lock);
        m_events.push_back(event);
    }
    m_go.notify_one();
}

void SharpFollower::SendHeld() {
    for (const Event &e : m_held) {
        Send(e);
    }
    m_held.clear();
}

void SharpFollower::Begin(Gpu &gpu, bool ahead) {
    // (many frames with no picture shown, as in fast forward: of those only the last few are kept, and drawn when one is)
    if (HeldFrames() == kFrames) {
        const auto oldest = std::find_if(m_held.begin(), m_held.end(), [](const Event &e) { return e.what == Event::kFrame; });
        oldest->frame->drawn.store(true, std::memory_order_release);
        m_held.erase(oldest);
        std::find_if(m_held.begin(), m_held.end(), [](const Event &e) { return e.what == Event::kFrame; })->frame->from = Gpu::NewRun(); // (as in SharpPicture::Begin)
    }
    Frame &f = *Free();
    *f.start = gpu;
    f.start->tape = nullptr;
    f.words.Clear();
    f.from = gpu.run;
    f.ahead = ahead;
    f.ended.store(false, std::memory_order_relaxed);
    f.drawn.store(false, std::memory_order_relaxed);
    gpu.tape = &f.words;
    m_frame = &f;
    const Event event{.what = Event::kFrame, .frame = &f};
    if (ahead || !m_held.empty() || m_sent >= kFrames) {
        m_held.push_back(event);
    } else {
        Send(event);
    }
}

void SharpFollower::Sure() {
    if (m_frame && m_frame->ahead) {
        SendHeld(); // (shown next: all there is will be drawn)
    }
}

void SharpFollower::End(Gpu &gpu) {
    if (!m_frame || gpu.tape != &m_frame->words) {
        return;
    }
    gpu.tape = nullptr;
    m_frame->to = gpu.run;
    m_frame->ended.store(true, std::memory_order_release);
    m_frame = nullptr;
    m_go.notify_one();
}

void SharpFollower::Back(uint64_t left, uint64_t now) {
    if (!m_held.empty() && m_held.back().what == Event::kFrame && m_held.back().frame->ahead) {
        m_held.back().frame->drawn.store(true, std::memory_order_release); // (never shown)
        m_held.pop_back();
    }
    const Event event{.what = Event::kBack, .from = left, .to = now};
    if (m_held.empty()) {
        Send(event);
    } else {
        m_held.push_back(event);
    }
}

void SharpFollower::Show(const Gpu &now) {
    SendHeld();
    Send({.what = Event::kShow, .now = &now});
    std::unique_lock<std::mutex> hold(m_lock);
    const uint64_t mine = ++m_asked;
    m_done.wait(hold, [&] { return m_shown == mine; });
    m_sent = 0;
}

void SharpFollower::Work() {
    for (;;) {
        Event event;
        {
            std::unique_lock<std::mutex> hold(m_lock);
            m_go.wait(hold, [this] { return !m_events.empty(); });
            event = m_events.front();
            m_events.pop_front();
        }
        switch (event.what) {
        case Event::kFrame:
            Open(event.frame->start->Rows());
            Follow(*event.frame);
            event.frame->drawn.store(true, std::memory_order_release);
            break;
        case Event::kBack:
            m_at = m_at == event.from ? event.to : m_at;
            break;
        case Event::kShow:
            Open(event.now->Rows());
            m_list.Finish(*m_chip, *event.now);
            m_open = false;
            {
                const std::lock_guard<std::mutex> hold(m_lock);
                m_shown++;
            }
            m_done.notify_one();
            break;
        case Event::kEnd:
            return;
        }
    }
}

// (the first thing after a picture: the list for the next)
void SharpFollower::Open(int rows) {
    if (m_open) {
        return;
    }
    m_open = true;
    m_list.Begin(m_memory.scale, rows - 1);
    if (!m_at) {
        m_list.Fill(0, 0, 1024, rows, 0);
    }
}

// SharpPicture::Plan's and Turn's work for one frame, as its words come
void SharpFollower::Follow(Frame &f) {
    const auto draw = [&](uint64_t w) { w >> 32 ? m_chip->Control(static_cast<uint32_t>(w)) : m_chip->Command(static_cast<uint32_t>(w)); };
    size_t at = 0;
    const auto starts = [&] {
        m_more.clear();
        m_chip->SharpBegin(*f.start);
        at = 0;
    };
    if (f.from != m_at) {
        starts();
    }
    for (;;) {
        const bool ended = f.ended.load(std::memory_order_acquire); // (looked at before the words: then these are all)
        const size_t count = f.words.Count();
        for (; at < count; at++) {
            const uint64_t w = f.words[at];
            if (at >= m_more.size()) {
                draw(w);
            } else if (w != m_more[at]) { // (not what was drawn ahead: from the frame's beginning, by the loop's next step)
                starts();
                at = static_cast<size_t>(-1);
            }
        }
        if (ended) {
            break;
        }
        std::unique_lock<std::mutex> hold(m_lock);
        m_go.wait_for(hold, std::chrono::microseconds(200), [&] { return f.ended.load(std::memory_order_acquire); });
    }
    const size_t count = f.words.Count();
    if (f.ahead) { // (the board will be put back to where it began)
        m_at = f.from;
        for (size_t n = m_more.size(); n < count; n++) {
            m_more.push_back(f.words[n]);
        }
    } else {
        m_at = f.to;
        m_more.erase(m_more.begin(), m_more.begin() + static_cast<ptrdiff_t>(std::min(m_more.size(), count)));
    }
}

} // namespace mare::zn
