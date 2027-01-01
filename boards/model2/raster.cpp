// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE. From MAME's model2_v.cpp, model2rd.ipp and segaic24.cpp (BSD-3-Clause): video.h.
//
// Drawing: the polygons from the nearest to the farthest, each pixel by the first that reaches it, as the board does so that what
// is far off is what is left out when time runs short; and the tile maps.
#include "video.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <thread>

namespace mare::model2 {

struct Video::Look {
    int left, right, top, bottom; // (the last column and row are in it)
    bool checker;
    uint32_t level;               // its light
    const uint16_t *r, *g, *b;    // what each light makes of its colour
    uint32_t lumaBase;
    int32_t detail;
    const uint8_t *sheet[2]; // (a byte to a texel)
    const uint32_t *words[2]; // (the same as the board keeps them)
    uint32_t width, height, x, y;
    bool wrapX, wrapY, mirrorX, mirrorY;
    bool fine; // a second, finer texture near the eye
    uint32_t fineLevel, fineX, fineY;
    uint32_t *out;
    int stride, band, thread, threads; // (rows are shared out by the band)
    int32_t finer;
    SharpList *list = nullptr;
    unsigned material = 0;
};

namespace {
constexpr uint32_t kDrawn = 0xFF000000; // (in m_solid: a polygon is here)

int Round(float v) {
    const float down = std::floor(v);
    return static_cast<int>(down) + (v - down > 0.5f);
}
constexpr uint32_t Mix(uint32_t x, uint32_t y, uint32_t a) { return (x + ((y - x) * a >> 8)) & 0x00FF00FF; }

// Twice the logarithm's half: 8 bits of fraction
struct Logs {
    uint8_t v[128];
    Logs() {
        static const uint8_t k[128] = {0,   2,   5,   8,   11,  14,  16,  19,  22,  25,  27,  30,  33,  35,  38,  40,  43,  46,  48,  51,  53,  56,  58,  61,  63,  65,
                                       68,  70,  73,  75,  77,  80,  82,  84,  87,  89,  91,  93,  96,  98,  100, 102, 104, 106, 109, 111, 113, 115, 117, 119, 121, 123,
                                       125, 127, 129, 132, 134, 136, 138, 140, 141, 143, 145, 147, 149, 151, 153, 155, 157, 159, 161, 162, 164, 166, 168, 170, 172, 173,
                                       175, 177, 179, 181, 182, 184, 186, 188, 189, 191, 193, 194, 196, 198, 200, 201, 203, 205, 206, 208, 209, 211, 213, 214, 216, 218,
                                       219, 221, 222, 224, 225, 227, 229, 230, 232, 233, 235, 236, 238, 239, 241, 242, 244, 245, 247, 248, 250, 251, 253, 254};
        memcpy(v, k, sizeof v);
    }
} const kLogs;
int32_t Log2(float v) {
    if (v < 0) {
        return 0;
    }
    uint32_t bits;
    memcpy(&bits, &v, 4);
    bits >>= 16;
    return (static_cast<int32_t>(bits >> 7) - 127) * 256 | kLogs.v[bits & 127];
}
} // namespace

void Video::TakeTexturesApart() {
    if (!texturesWritten) {
        return;
    }
    texturesWritten = false;
    constexpr size_t kPart = 1024; // (words: two rows of half a sheet's width)
    for (int n = 0; n < 2; n++) {
        for (size_t from = 0; from < textures[n].size(); from += kPart / 4) {
            const uint32_t *in = &textures[n][from];
            if (!m_everApart || memcmp(in, &m_apartOf[n][from], kPart)) {
                memcpy(&m_apartOf[n][from], in, kPart);
                // (a sheet of 2048 by 1024 is kept as 1024 by 2048: its right half after its left; four texels, two by two, to 16 bits)
                for (size_t i = 0; i < kPart / 4 * 2; i++) {
                    const uint32_t place = static_cast<uint32_t>(from * 2 + i), four = in[i >> 1] >> (i & 1) * 16;
                    const uint32_t row = place / 512 * 2, x = (place & 511) * 2 + (row >= kSheetHeight ? 1024 : 0);
                    uint8_t *out = &m_texels[n][(row & (kSheetHeight - 1)) * kSheetWidth + x];
                    out[0] = static_cast<uint8_t>((four >> 12 & 15) << 4);
                    out[1] = static_cast<uint8_t>((four >> 8 & 15) << 4);
                    out[kSheetWidth] = static_cast<uint8_t>((four >> 4 & 15) << 4);
                    out[kSheetWidth + 1] = static_cast<uint8_t>((four & 15) << 4);
                }
            }
        }
    }
    m_everApart = true;
}

template <bool kHoles> uint32_t Video::Texel(const Look &look, int level, int32_t su, int32_t sv) {
    uint32_t width, height, baseX, baseY;
    int which;
    uint32_t u = static_cast<uint32_t>(su), v = static_cast<uint32_t>(sv);
    if (level < 0) {
        width = height = 128;
        baseX = look.fineX;
        baseY = look.fineY;
        which = 1;
        u <<= 1u << look.fineLevel;
        v <<= 1u << look.fineLevel;
    } else { // (each smaller one lies in the other sheet, at half the place counted from the corner)
        width = look.width >> level;
        height = look.height >> level;
        baseX = static_cast<uint32_t>(static_cast<int32_t>(look.x - 2048) >> level) & 2047;
        baseY = static_cast<uint32_t>(static_cast<int32_t>(look.y - 1024) >> level) & 1023;
        which = level & 1;
        u = static_cast<uint32_t>(su >> level);
        v = static_cast<uint32_t>(sv >> level);
    }
    if (look.mirrorX && (u & width << 8)) {
        u = ~u;
    }
    if (look.mirrorY && (v & height << 8)) {
        v = ~v;
    }
    u -= 0x80;
    v -= 0x80;
    uint32_t fu = u & 0xFF, fv = v & 0xFF;
    uint32_t u0 = u >> 8 & (width - 1), u1 = (u0 + 1) & (width - 1), v0 = v >> 8 & (height - 1), v1 = (v0 + 1) & (height - 1);
    if (!look.wrapX && !u1) {
        if (fu >= 0x80) {
            u0 = 0, u1 = 1, fu = 0;
        } else {
            u1 = u0, u0--, fu = 0x100;
        }
    }
    if (!look.wrapY && !v1) {
        if (fv >= 0x80) {
            v0 = 0, v1 = 1, fv = 0;
        } else {
            v1 = v0, v0--, fv = 0x100;
        }
    }
    uint32_t a, b, c, d;
    if (baseX + width <= kSheetWidth && baseY + height <= kSheetHeight) [[likely]] {
        const uint8_t *const sheet = look.sheet[which] + baseX, *const above = sheet + (baseY + v0) * kSheetWidth, *const below = sheet + (baseY + v1) * kSheetWidth;
        a = above[u0], b = above[u1], c = below[u0], d = below[u1];
    } else { // (over the sheet's edge: on where the words go on)
        const uint32_t *words = look.words[which];
        const auto at = [&](uint32_t x, uint32_t y) {
            uint32_t x2 = baseX + x, y2 = baseY + y;
            if (x2 >= 1024) {
                x2 -= 1024;
                y2 ^= 1024;
            }
            const uint32_t place = y2 / 2 * 512 + x2 / 2;
            const uint32_t word = words[place >> 1 & 0x3FFFF] >> (place & 1) * 16;
            return (word >> ((y & 1 ? 0 : 8) + (x & 1 ? 0 : 4)) & 15) << 4;
        };
        a = at(u0, v0), b = at(u1, v0), c = at(u0, v1), d = at(u1, v1);
    }
    if constexpr (kHoles) { // (F is a hole; what is solid is counted in the upper half, and a hole takes its neighbour's light)
        const auto solid = [](uint32_t t) { return t != 0xF0 ? t | 0x00800000 : t; };
        a = solid(a), b = solid(b), c = solid(c), d = solid(d);
        const auto pair = [](uint32_t &x, uint32_t &y) {
            if (x == 0xF0) {
                x = y & 0xFF;
            }
            if (y == 0xF0) {
                y = x & 0xFF;
            }
        };
        pair(a, b);
        pair(c, d);
        uint32_t top = Mix(a, b, fu), bottom = Mix(c, d, fu);
        pair(top, bottom);
        return Mix(top, bottom, fv);
    }
    return Mix(Mix(a, b, fu), Mix(c, d, fu), fv);
}

template <bool kTexture, bool kHoles> void Video::Span(const Look &look, int y, int x0, int x1, float z, float u, float v, float dz, float du, float dv) const {
    if (look.list) {
        look.list->Span(look.material, y, x0, x1, z, u, v, dz, du, dv);
        return;
    }
    uint32_t *const out = look.out + y * look.stride;
    int step = 1;
    if (look.checker) {
        if (!((x0 ^ y) & 1)) {
            x0++;
            z += dz;
            u += du;
            v += dv;
        }
        step = 2;
        dz *= 2;
        du *= 2;
        dv *= 2;
    }
    if constexpr (!kTexture) {
        const uint32_t light = look.level >> 2;
        const uint32_t colour = Colour(look.r[light], look.g[light], look.b[light]) | kDrawn;
        for (int x = x0; x < x1; x += step) {
            if (!out[x]) {
                out[x] = colour;
            }
        }
    } else {
        const int most = 30 - std::countl_zero(std::min(look.width, look.height));
        for (int x = x0; x < x1; x += step, z += dz, u += du, v += dv) {
            if (out[x]) {
                continue;
            }
            const float w = 1.0f / z;
            int32_t far = Log2(w) - look.detail;
            if (look.finer && far > 0) {
                far = std::max(far - look.finer, 0);
            }
            const int level = std::clamp(far >> 7, 0, most);
            const int32_t tu = static_cast<int32_t>(static_cast<int64_t>(u * w * 256.0f)), tv = static_cast<int32_t>(static_cast<int64_t>(v * w * 256.0f));
            uint32_t t = Texel<kHoles>(look, level, tu, tv);
            if (far > 0 && level < most) {
                t = Mix(t, Texel<kHoles>(look, level + 1, tu, tv), static_cast<uint32_t>(far & 127) << 1);
            } else if (look.fine && far < 0) {
                t = Mix(t, Texel<kHoles>(look, -1, tu, tv), static_cast<uint32_t>(std::min(-far >> look.fineLevel, 127)));
            }
            if constexpr (kHoles) {
                if (t < 0x00400000) {
                    continue;
                }
                t &= 0xFF;
            }
            const uint32_t light = std::min(luma[(look.lumaBase + (t >> 1)) & 0x7FFF] * look.level / 256, 0x3Fu);
            out[x] = Colour(look.r[light], look.g[light], look.b[light]) | kDrawn;
        }
    }
}

// Between the left edge and the right of each line whose middle is inside
template <bool kTexture, bool kHoles> void Video::Fill(const Look &look, const Point *v, int count) const {
    int first = 0;
    float bottom = v[0].y;
    for (int i = 1; i < count; i++) {
        if (v[i].y < v[first].y) {
            first = i;
        }
        bottom = std::max(bottom, v[i].y);
    }
    const int y0 = std::max(Round(std::clamp(v[first].y, -1e6f, 1e6f)), look.top), y1 = std::min(Round(std::clamp(bottom, -1e6f, 1e6f)), look.bottom + 1);
    if (y0 >= y1) {
        return;
    }
    struct Edge { // from one corner down to the next
        int from, to, step;
        float x, dx, z, dz, u, du, w, dw;
    } edges[2] = {{first, first, count - 1, 0, 0, 0, 0, 0, 0, 0, 0}, {first, first, 1, 0, 0, 0, 0, 0, 0, 0, 0}};
    const auto advance = [&](Edge &e, float y) { // to the one that crosses y
        while (v[e.to].y <= y) {
            const int n = (e.to + e.step) % count;
            if (v[n].y < v[e.to].y || n == first) { // (the bottom)
                return false;
            }
            e.from = e.to;
            e.to = n;
            const Point &a = v[e.from], &b = v[e.to];
            if (b.y > a.y) {
                const float over = 1.0f / (b.y - a.y);
                e.dx = (b.x - a.x) * over;
                e.dz = (b.z - a.z) * over;
                e.du = (b.u - a.u) * over;
                e.dw = (b.v - a.v) * over;
            }
        }
        return true;
    };
    for (int y = y0; y < y1; y++) {
        if (look.threads > 1 && y / look.band % look.threads != look.thread) {
            continue;
        }
        const float middle = static_cast<float>(y) + 0.5f;
        if (!advance(edges[0], middle) || !advance(edges[1], middle)) {
            return;
        }
        float at[2][4];
        for (int s = 0; s < 2; s++) {
            const Edge &e = edges[s];
            const Point &a = v[e.from];
            const float down = middle - a.y;
            at[s][0] = a.x + down * e.dx;
            at[s][1] = a.z + down * e.dz;
            at[s][2] = a.u + down * e.du;
            at[s][3] = a.v + down * e.dw;
        }
        const float *l = at[0], *r = at[1];
        if (l[0] > r[0]) {
            std::swap(l, r);
        }
        const int x0 = std::max(Round(std::max(l[0], -1e6f)), look.left), x1 = std::min(Round(std::min(r[0], 1e6f)), look.right + 1);
        if (x0 >= x1) {
            continue;
        }
        const float over = r[0] > l[0] ? 1.0f / (r[0] - l[0]) : 0.0f, in = static_cast<float>(x0) + 0.5f - l[0];
        const float dz = (r[1] - l[1]) * over, du = (r[2] - l[2]) * over, dw = (r[3] - l[3]) * over;
        Span<kTexture, kHoles>(look, y, x0, x1, l[1] + in * dz, l[2] + in * du, l[3] + in * dw, dz, du, dw);
    }
}

void Video::DrawPolygon(const Polygon &p, const Target &to) const {
    const uint16_t *h = p.header;
    const int scale = to.scale;
    Look look{};
    look.left = std::max(p.viewport[0] + xOffset, 0) * scale;
    look.right = (std::min(p.viewport[2] + xOffset, kWidth - 1) + 1) * scale - 1;
    look.top = std::max(384 - p.viewport[3] + yOffset, 0) * scale;
    look.bottom = (std::min(384 - p.viewport[1] + yOffset, kHeight - 1) + 1) * scale - 1;
    if (look.left > look.right || look.top > look.bottom) {
        return;
    }
    const bool texture = h[0] & 0x4000, holes = h[0] & 0x2000;
    if (!texture && holes) {
        return; // (nothing of it is solid)
    }
    look.out = to.out;
    look.stride = kWidth * scale;
    look.band = 8 * scale;
    look.thread = to.thread;
    look.threads = to.threads;
    look.finer = to.finer;
    look.checker = h[0] >> 15;
    look.level = p.luma;
    look.lumaBase = static_cast<uint32_t>(h[1] & 0xFF) << 7;
    look.detail = p.detail;
    const uint32_t colour = palette[0x1000 + (h[3] >> 6 & 0x3FF)];
    look.r = &translation[(colour & 31) << 8];
    look.g = &translation[0x2000 + ((colour >> 5 & 31) << 8)];
    look.b = &translation[0x4000 + ((colour >> 10 & 31) << 8)];

    if (to.list) {
        look.list = to.list;
        auto &d = to.list->data;
        look.material = unsigned(d.size());
        d.insert(d.end(), {h[0], h[2], colour, look.level, look.lumaBase, unsigned(look.detail)});
    }
    Point v[10];
    for (int i = 0; i < p.count; i++) {
        const float over = 1.0f / (p.points[i].z + 1.17549435e-38f);
        v[i].x = static_cast<float>(xOffset + p.center[0]) + p.points[i].x * over;
        v[i].y = static_cast<float>(384 - p.center[1] + yOffset) - p.points[i].y * over;
        if (!(std::fabs(v[i].x) < 1e9f && std::fabs(v[i].y) < 1e9f)) {
            return;
        }
        if (scale > 1) {
            v[i].x *= static_cast<float>(scale);
            v[i].y *= static_cast<float>(scale);
        }
        v[i].z = over;
        v[i].u = p.points[i].u * over * 0.125f;
        v[i].v = p.points[i].v * over * 0.125f;
    }
    if (!texture) {
        Fill<false, false>(look, v, p.count);
        return;
    }
    look.mirrorX = h[0] >> 8 & 1;
    look.mirrorY = h[0] >> 9 & 1;
    look.wrapX = (h[0] >> 6 & 1) && !look.mirrorX;
    look.wrapY = (h[0] >> 7 & 1) && !look.mirrorY;
    const int sheet = h[2] >> 12 & 1;
    look.words[0] = textures[sheet].data();
    look.words[1] = textures[sheet ^ 1].data();
    look.sheet[0] = m_texels[sheet].data();
    look.sheet[1] = m_texels[sheet ^ 1].data();
    look.width = 32u << (h[0] & 7);
    look.height = 32u << (h[0] >> 3 & 7);
    look.x = 32u * (h[2] & 0x3F);
    look.y = 32u * (h[2] >> 6 & 0x1F);
    look.fine = h[0] >> 12 & 1;
    look.fineLevel = h[0] >> 10 & 3;
    look.fineX = (h[2] >> 13 & 1) * 128u;
    look.fineY = (h[2] >> 14 & 3) * 128u;
    if (holes) {
        Fill<true, true>(look, v, p.count);
    } else {
        Fill<true, false>(look, v, p.count);
    }
}

// The windows from the last to the first, and in each the polygons from the nearest on
std::vector<uint16_t> Video::OnShow() {
    const std::vector<Polygon> &all = *m_shown;
    std::vector<uint16_t> depths;
    depths.reserve(all.size());
    for (size_t i = 0; i < all.size(); i++) {
        int32_t &head = m_heads[all[i].depth];
        if (head < 0) {
            depths.push_back(all[i].depth);
        }
        head = static_cast<int32_t>(i);
    }
    std::sort(depths.begin(), depths.end());
    return depths;
}

void Video::DrawPolygons(const Target &to, const std::vector<uint16_t> &depths) const {
    for (int window = static_cast<int>(m_shownWindows); window >= 0; window--) {
        for (const uint16_t depth : depths) {
            for (int32_t i = m_heads[depth]; i >= 0; i = (*m_shown)[static_cast<size_t>(i)].next) {
                const Polygon &p = (*m_shown)[static_cast<size_t>(i)];
                if (p.window == window) {
                    DrawPolygon(p, to);
                }
            }
        }
    }
}

// ---- The larger picture ----

struct Video::Larger {
    int scale;
    std::unique_ptr<SharpList> list;
    bool ready = false;
    std::vector<uint32_t> solid, picture, front = std::vector<uint32_t>(kWidth * kHeight);
    uint64_t solidOf = 0; // (the list in `solid`; 0: none)
};

// ---- The threads ----

// (whoever is free takes the next part: a thread the system has not woken yet holds nothing up)
struct Video::Hands {
    const int threads;

    explicit Hands(int threads_) : threads(threads_) {
        for (int i = 1; i < threads; i++) {
            m_hands.emplace_back([this] {
                std::unique_lock<std::mutex> hold(m_lock);
                for (;;) {
                    m_go.wait(hold, [&] { return m_end || m_next < threads; });
                    if (m_end) {
                        return;
                    }
                    Part(hold);
                }
            });
        }
    }
    ~Hands() {
        {
            const std::lock_guard<std::mutex> hold(m_lock);
            m_end = true;
        }
        m_go.notify_all();
        for (std::thread &t : m_hands) {
            t.join();
        }
    }
    // `work` for each part's number, as many as there are threads
    template <class Work> void All(Work &work) {
        std::unique_lock<std::mutex> hold(m_lock);
        m_work = [](void *context, int part) { (*static_cast<Work *>(context))(part); };
        m_context = &work;
        m_left = threads;
        m_next = 0;
        m_go.notify_all();
        while (m_next < threads) {
            Part(hold);
        }
        m_done.wait(hold, [&] { return m_left == 0; });
    }

private:
    void Part(std::unique_lock<std::mutex> &hold) {
        const int part = m_next++;
        hold.unlock();
        m_work(m_context, part);
        hold.lock();
        if (--m_left == 0) {
            m_done.notify_one();
        }
    }
    std::vector<std::thread> m_hands;
    std::mutex m_lock;
    std::condition_variable m_go, m_done;
    void (*m_work)(void *context, int part) = nullptr;
    void *m_context = nullptr;
    int m_next = 1 << 30, m_left = 0;
    bool m_end = false;
};

Video::Video() : m_hands(std::make_unique<Hands>(1)) {}
Video::~Video() = default;

void Video::SetThreads(int threads) {
    if (threads != m_hands->threads) {
        m_hands = std::make_unique<Hands>(std::max(1, threads));
    }
}
const SharpList *Video::CardList() const {
    return m_larger && m_larger->ready ? m_larger->list.get() : nullptr;
}
void Video::SetSharp(int scale, bool onCard) {
    if (scale != Sharp() || (m_larger && bool(m_larger->list) != onCard)) {
        m_larger.reset();
        if (scale > 1) {
            m_larger = std::make_unique<Larger>();
            m_larger->scale = scale;
            if (onCard) {
                m_larger->list = std::make_unique<SharpList>();
            } else {
                m_larger->solid.resize(static_cast<size_t>(kWidth * kHeight * scale * scale));
            }
        }
    }
}
int Video::Sharp() const { return m_larger ? m_larger->scale : 1; }
std::vector<uint32_t> &Video::SharpPicture() {
    static std::vector<uint32_t> none;
    return m_larger ? m_larger->picture : none;
}

namespace {
using Clock = std::chrono::steady_clock;
uint64_t Since(Clock::time_point from) { return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - from).count()); }
} // namespace

// Each part has its own rows, eight in turn
void Video::DrawSolid(int back) {
    Larger *const l = m_larger.get();
    const uint64_t number = back ? m_held[back - 1].number : m_list;
    const bool small = m_solidOf != number, large = l && l->solidOf != number;
    if (!small && !large) {
        return;
    }
    m_shown = back ? &m_held[back - 1].polygons : &m_polygons;
    m_shownWindows = back ? m_held[back - 1].windows : m_sort.window;
    TakeTexturesApart();
    const std::vector<uint16_t> depths = OnShow();
    const int threads = m_hands->threads, scale = l ? l->scale : 1, stride = kWidth * scale;
    const int32_t finer = static_cast<int32_t>(std::lround(std::log2(static_cast<double>(scale)) * 128));
    // (one after the other, so that the larger one's whole time is known, the waits for its threads in it)
    if (small) {
        auto work = [&](int thread) {
            for (int band = thread * 8; band < kHeight; band += threads * 8) {
                std::fill_n(m_solid.data() + band * kWidth, std::min(8, kHeight - band) * kWidth, 0u);
            }
            DrawPolygons({m_solid.data(), 1, thread, threads, nullptr, 0}, depths);
        };
        m_hands->All(work);
    }
    if (large && l->list) {
        const auto from = Clock::now();
        auto &q = *l->list;
        q.Begin(scale, kWidth, kHeight);
        // Keep the sheets and lighting as they were when the list was
        // drawn. The board can change them before the picture is shown.
        for (int i = 0; i < 2; ++i) {
            q.data[2 + i] = q.Append(textures[i].data(), textures[i].size() * 4);
        }
        q.data[4] = q.Append(luma.data(), luma.size());
        q.data[5] = q.Append(translation.data(), translation.size() * 2);
        q.data[6] = q.Append(m_gamma, sizeof m_gamma);
        q.data[7] = q.Append(kLogs.v, sizeof kLogs.v);
        q.data[8] = unsigned(finer);
        DrawPolygons({nullptr, scale, 0, 1, &q, finer}, depths);
        q.Finish(kWidth, kHeight);
        l->ready = false;
        m_sharpNs += Since(from);
    } else if (large) {
        const auto from = Clock::now();
        auto work = [&](int thread) {
            for (int band = thread * 8; band < kHeight; band += threads * 8) {
                std::fill_n(l->solid.data() + static_cast<ptrdiff_t>(band) * scale * stride, std::min(8, kHeight - band) * scale * stride, 0u);
            }
            DrawPolygons({l->solid.data(), scale, thread, threads, nullptr, finer}, depths);
        };
        m_hands->All(work);
        m_sharpNs += Since(from);
    }
    for (const uint16_t depth : depths) {
        m_heads[depth] = -1;
    }
    m_solidOf = number;
    if (l) {
        l->solidOf = number;
    }
}

// The polygons over `picture` (the maps behind them), and the larger picture whole: over the same, the polygons and the maps in front
void Video::DrawLists(uint32_t *picture, int back) {
    constexpr uint32_t kNothing = 0x01000000;
    DrawSolid(back);
    if (Larger *const l = m_larger.get()) {
        const auto from = Clock::now();
        std::fill(l->front.begin(), l->front.end(), kNothing);
        for (int layer = 3; layer >= 0; layer--) {
            DrawTiles(l->front.data(), layer, true, false);
        }
        if (l->list) {
            auto &q = *l->list;
            auto *layers = q.data.data() + q.data[1];
            constexpr size_t n = kWidth * kHeight;
            memcpy(layers, picture, n * 4);
            memcpy(layers + n, l->front.data(), n * 4);
            l->ready = true;
        } else {
            l->picture.resize(l->solid.size());
            const int threads = m_hands->threads, scale = l->scale, stride = kWidth * scale;
            auto work = [&](int thread) {
                for (int band = thread * 8; band < kHeight; band += threads * 8) {
                    for (int y = band * scale; y < std::min(band + 8, kHeight) * scale; y++) {
                        const uint32_t *behind = picture + y / scale * kWidth, *before = l->front.data() + y / scale * kWidth;
                        const uint32_t *solid = l->solid.data() + static_cast<ptrdiff_t>(y) * stride;
                        uint32_t *out = l->picture.data() + static_cast<ptrdiff_t>(y) * stride;
                        for (int x = 0; x < kWidth; x++) {
                            for (int n = 0; n < scale; n++, solid++, out++) {
                                *out = (before[x] != kNothing ? before[x] : *solid ? *solid : behind[x]) | 0xFF000000;
                            }
                        }
                    }
                }
            };
            m_hands->All(work);
        }
        m_sharpNs += Since(from);
    }
    for (size_t i = 0; i < static_cast<size_t>(kWidth) * kHeight; i++) {
        picture[i] = m_solid[i] ? m_solid[i] & 0xFFFFFF : picture[i];
    }
}

// ---- Tiles ----

// Part of a line of one of the four maps. The mask has a bit for each 8 pixels: which of a pair of maps is seen there
void Video::DrawLine(uint32_t *out, int map, int y, int x0, int x1, uint32_t scrollX, uint32_t line, const uint16_t *mask, bool inside, bool front, bool opaque) {
    const uint16_t *row = &tiles[static_cast<size_t>(map) * 0x1000 + (line >> 3 & 63) * 64];
    for (int x = x0; x < x1;) {
        const uint32_t at = (static_cast<uint32_t>(x) + scrollX) & 0x1FF;
        const int end = std::min(x1, x + 8 - static_cast<int>(at & 7));
        const uint16_t tile = row[at >> 3];
        const bool here = static_cast<bool>(tile & 0x8000) == front;
        if (!here) {
            x = end;
            continue;
        }
        const uint16_t *pattern = &characters[(tile & 0x3FFF) * 16u + (line & 7) * 2];
        const uint32_t bits = static_cast<uint32_t>(pattern[0]) << 16 | pattern[1];
        const uint32_t *pens = &m_pens[(tile >> 7 & 0xFF) * 16u];
        for (uint32_t n = at & 7; x < end; x++, n++) {
            if (mask && static_cast<bool>(mask[y * 4 + (x >> 7)] >> (15 - (x >> 3 & 15)) & 1) != inside) {
                continue;
            }
            const uint32_t pen = bits >> (28 - n * 4) & 15;
            if (pen || opaque) {
                out[x] = pens[pen];
            }
        }
    }
}

void Video::DrawTiles(uint32_t *picture, int layer, bool front, bool opaque) {
    const uint16_t scrollX = tiles[0x5000 + static_cast<size_t>(layer)], scrollY = tiles[0x5004 + static_cast<size_t>(layer)];
    const uint16_t control = tiles[0x5004 + static_cast<size_t>(layer & 2)];
    if (scrollY & 0x8000) {
        return; // off
    }
    const uint16_t *lines = &tiles[0x4000 + static_cast<size_t>(layer) * 0x200];
    const bool byLine = scrollX & 0x8000;
    if (!(control & 0x6000)) { // the two maps of a pair share the screen by a mask
        const uint16_t *mask = &tiles[layer & 2 ? 0x6800 : 0x6000];
        for (int y = 0; y < kHeight; y++) {
            DrawLine(picture + y * kWidth, layer, y, 0, kWidth, 0u - (byLine ? lines[y] : scrollX), (scrollY + static_cast<uint32_t>(y)) & 0x1FF, mask, layer & 1, front, opaque);
        }
        return;
    }
    if (layer & 1) {
        return; // (drawn with the other of its pair)
    }
    for (int y = 0; y < kHeight; y++) { // ... or the screen is split across or down, as one map of twice the size would scroll
        const uint32_t h = byLine ? lines[y] : scrollX, line = (scrollY + static_cast<uint32_t>(y)) & 0x1FF;
        uint32_t *out = picture + y * kWidth;
        if ((control >> 13 & 3) == 1) {
            const uint32_t split = (0u - scrollY) & 0x1FF;
            const int which = layer ^ ((0u - scrollY) & 0x200 ? 0 : 1) ^ (static_cast<uint32_t>(y) >= split ? 1 : 0);
            DrawLine(out, which, y, 0, kWidth, 0u - h, line, nullptr, false, front, opaque);
        } else {
            const int split = std::min(static_cast<int>(h & 0x1FF), kWidth), which = layer ^ (h & 0x200 ? 0 : 1);
            DrawLine(out, which, y, 0, split, 0u - h, line, nullptr, false, front, opaque);
            DrawLine(out, which ^ 1, y, split, kWidth, 0u - h, line, nullptr, false, front, opaque);
        }
    }
}

void Video::Draw(uint32_t *picture, int back) {
    const auto colour = [&](uint32_t r, uint32_t g, uint32_t b) { return Colour(translation[0x40 + r * 0x100], translation[0x2040 + g * 0x100], translation[0x4040 + b * 0x100]); };
    for (size_t i = 0; i < std::size(m_pens); i++) {
        m_pens[i] = colour(palette[i] & 31, palette[i] >> 5 & 31, palette[i] >> 10 & 31);
    }
    std::fill(picture, picture + kWidth * kHeight, m_pens[0]);
    DrawTiles(picture, 3, false, true);
    DrawTiles(picture, 2, false, true);
    DrawTiles(picture, 1, false, false);
    DrawTiles(picture, 0, false, false);
    if (testMode) {
        if (m_larger) {
            m_larger->picture.clear();
            m_larger->ready = false;
        }
        const uint16_t *frame = frames[shownFrame & 1].data();
        for (int y = 0; y < kHeight; y++) {
            for (int x = 0; x < kWidth; x++) {
                const uint16_t p = frame[static_cast<uint32_t>((x - xOffset) + (y + 128 - yOffset) * 512) & 0x3FFFF];
                picture[y * kWidth + x] = colour(p >> 5 & 31, p >> 10 & 31, p & 31);
            }
        }
    } else {
        DrawLists(picture, back);
    }
    for (int layer = 3; layer >= 0; layer--) {
        DrawTiles(picture, layer, true, false);
    }
}

} // namespace mare::model2
