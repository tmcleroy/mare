// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
//
// The strips handed on as a scene is read (ta::Scene::Parse's `strips`: the GPU's picture of a NAOMI 2 game) are the triangles
// its lists would have held: the same ones, in the same order, with the same corners, whatever kinds of strips come.
#include "../video/ta_scene.h"

#include <algorithm>
#include <bit>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <random>

using namespace naomicomp;

namespace {
uint32_t Bits(float f) {
    return std::bit_cast<uint32_t>(f);
}

// (as the renderer finds which to draw)
bool Seen(const ta::Triangle &t, const ta::Params &p) {
    const double area = ta::AreaOf(t.v[0], t.v[1], t.v[2]);
    const unsigned cull = (p.isp >> 27) & 3;
    return area != 0 && std::isfinite(area) && !(cull == 2 && area < 0) && !(cull == 3 && area > 0);
}

// What comes, as triangles again
struct Taken {
    enum : bool { kTakes = true };
    static bool Far(float x, float y) {
        return std::abs(x) > 4096 || std::abs(y) > 4096;
    }
    static bool Plain(uint32_t) {
        return false; // (each corner as Parse reads it)
    }
    std::vector<ta::Vertex> corners;
    std::vector<ta::Triangle> lists[2];
    ta::Triangle as;
    int to = 0;
    size_t shared = 0, whole = 0, since = 0;
    bool apart = true; // (no corner made before a triangle by itself is used after it: the darker copies go by stretches)
    void Strip(ta::Scene &, int list, uint32_t params, uint32_t tiles, bool shadow) {
        to = list == 4, as.params = params, as.tiles = tiles, as.shadow = shadow, as.inside = 0;
    }
    void More() {}
    uint32_t Corner(const uint32_t *, float, uint32_t) {
        return 0;
    }
    uint32_t Corner(const ta::Vertex &v, float x) {
        corners.push_back(v);
        corners.back().x = x;
        return static_cast<uint32_t>(corners.size() - 1);
    }
    void Triangle(uint32_t a, uint32_t b, uint32_t c) {
        apart = apart && std::min({a, b, c}) >= since;
        as.v[0] = corners[a], as.v[1] = corners[b], as.v[2] = corners[c];
        lists[to].push_back(as);
        shared++;
    }
    void Whole(ta::Scene &scene, int list) {
        if (const ta::Triangle &t = scene.lists[list].back(); Seen(t, scene.params[t.params])) { // (the renderer looks at these itself)
            lists[list == 4].push_back(t);
        }
        since = corners.size();
        whole++;
    }
};

bool Same(const ta::Vertex &a, const ta::Vertex &b) {
    const float x[13] = {a.x, a.y, a.z, a.u, a.v, a.base.a, a.base.r, a.base.g, a.base.b, a.offset.a, a.offset.r, a.offset.g, a.offset.b};
    const float y[13] = {b.x, b.y, b.z, b.u, b.v, b.base.a, b.base.r, b.base.g, b.base.b, b.offset.a, b.offset.r, b.offset.g, b.offset.b};
    return std::memcmp(x, y, sizeof(x)) == 0;
}

std::vector<uint32_t> Scene(std::mt19937 &random) {
    std::vector<uint32_t> out;
    auto pick = [&](uint32_t n) { return static_cast<uint32_t>(random() % n); };
    auto place = [&]() -> float {
        switch (pick(40)) {
        case 0: return 1e8f;
        case 1: return -9000.f;
        case 2: return std::numeric_limits<float>::infinity();
        case 3: return std::numeric_limits<float>::quiet_NaN();
        default: return static_cast<float>(pick(64)) * 10.f; // (few places: many triangles with no size)
        }
    };
    for (const uint32_t list : {0u, 2u, 4u}) {
        for (int polygon = 0; polygon < 60; polygon++) {
            if (pick(12) == 0) {
                const uint32_t clip[8] = {1u << 29, 0, 0, 0, pick(8), pick(4), 10 + pick(9), 8 + pick(6)};
                out.insert(out.end(), clip, clip + 8);
            }
            const bool sprite = pick(10) == 0, texture = pick(2), volume = pick(8) == 0, offset = pick(2), gouraud = pick(5) != 0, uv16 = pick(3) == 0;
            const uint32_t colour = volume ? (pick(2) ? 0 : 2) : pick(4);
            const uint32_t pcw = (sprite ? 5u : 4u) << 29 | list << 24 | pick(2) << 23 | pick(4) << 16 | pick(2) << 7 | (volume && !sprite ? 1u << 6 : 0) | (sprite ? 0 : colour << 4) |
                                 (texture ? 1u << 3 : 0) | (offset ? 1u << 2 : 0) | (gouraud ? 1u << 1 : 0) | (uv16 ? 1u : 0);
            uint32_t header[16] = {pcw, pick(4) << 27 | 6u << 29, pick(2) << 20 | 1u << 29, pick(1000), random(), random(), random(), random()};
            for (int i = 8; i < 16; i++) {
                header[i] = Bits(static_cast<float>(pick(100)) / 99.f);
            }
            const bool longHeader = !sprite && colour == 2 && ((texture && offset) || volume);
            out.insert(out.end(), header, header + (longHeader ? 16 : 8));
            const bool wide = sprite || (texture && (colour == 1 || volume));
            const uint32_t vertices = pick(14);
            const bool flat = pick(8) == 0; // (all on a line: no size, or so little that adding `slide` gives them one, or turns them round)
            for (uint32_t i = 0; i < vertices; i++) {
                uint32_t v[16] = {7u << 29 | (i + 1 == vertices || pick(7) == 0 ? 1u << 28 : 0), Bits(place()), Bits(place()), Bits(pick(30) ? 1.f / static_cast<float>(1 + pick(50)) : -1.f)};
                for (int k = 4; k < 16; k++) {
                    v[k] = colour == 0 && k >= 6 ? static_cast<uint32_t>(random()) : Bits(static_cast<float>(pick(100)) / 99.f);
                }
                if (flat && !sprite) {
                    const float along = static_cast<float>(pick(4480)) / 7.f;
                    v[1] = Bits(along), v[2] = Bits(along * (i % 5 ? 1.f : 1.0000002f));
                }
                if (pick(20) == 0) {
                    v[8] = 7u << 29 | pick(1u << 28); // (a 64-byte one's second half that looks like another vertex)
                }
                if (sprite) {
                    for (int k = 4; k < 12; k++) {
                        v[k] = Bits(static_cast<float>(pick(64)));
                    }
                }
                out.insert(out.end(), v, v + (wide ? 16 : 8));
            }
        }
        const uint32_t end[8] = {};
        out.insert(out.end(), end, end + 8);
    }
    if (pick(4) == 0) { // (cut short anywhere)
        out.resize(out.size() - 8 * pick(20));
    }
    return out;
}
} // namespace

int main() {
    auto pvr = std::make_unique<Pvr>();
    std::mt19937 random(1);
    size_t shared = 0, whole = 0;
    for (int n = 0; n < 2000; n++) {
        const std::vector<uint32_t> data = Scene(random);
        const float slide = n % 3 == 0 ? 53.f : 0.f;
        // (now and then a pass's stretch left out, as machine/ta_passes.h finds them)
        std::vector<ta::Span> out;
        if (n % 5 == 0 && data.size() > 800) {
            out.push_back({400, 640});
        }
        ta::Scene before(*pvr), now(*pvr);
        before.measure = now.measure = true, before.seenOnly = now.seenOnly = slide == 0; // (moved, the renderer looks which are seen once they are)
        before.passesLeftOut = now.passesLeftOut = &out;
        now.slide = slide;
        Taken taken;
        before.Parse(data);
        now.Parse(data, taken);
        const bool measured = before.least == now.least && before.most == now.most;
        bool same = measured && taken.apart && before.params.size() == now.params.size() && before.lists[2].size() == now.lists[2].size() && now.lists[0].empty() && now.lists[4].empty() &&
                    before.insides.size() == now.insides.size();
        for (int l = 0; l < 2 && same; l++) {
            std::vector<ta::Triangle> &want = before.lists[l ? 4 : 0];
            if (slide != 0) { // (which are seen: looked at once Widen has moved them)
                std::erase_if(want, [&](ta::Triangle t) {
                    for (ta::Vertex &v : t.v) {
                        v.x += slide;
                    }
                    return !Seen(t, before.params[t.params]);
                });
            }
            same = want.size() == taken.lists[l].size();
            for (size_t i = 0; i < want.size() && same; i++) {
                ta::Triangle &a = want[i];
                const ta::Triangle &b = taken.lists[l][i];
                same = a.params == b.params && a.tiles == b.tiles && a.shadow == b.shadow && a.inside == b.inside;
                for (int k = 0; k < 3 && same; k++) {
                    a.v[k].x += slide;
                    same = Same(a.v[k], b.v[k]);
                }
            }
        }
        if (!same) {
            printf("scene %d: the strips are not its triangles\n", n);
            return 1;
        }
        shared += taken.shared, whole += taken.whole;
    }
    printf("ta strips: 2000 scenes the same: %zu triangles in strips, %zu by themselves\n", shared, whole);
    return shared > 10000 && whole > 1000 ? 0 : 1;
}
