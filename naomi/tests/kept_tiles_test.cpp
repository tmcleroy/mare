// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// A picture for a texture of which only a part is kept (video/soft_render.cpp): the tiles outside it aren't drawn, nor are the
// polygons wholly outside looked at. What is kept must be the same to the byte as with all of it drawn: made-up scenes of
// polygons and shadow volumes, many of them past the kept part's edges, drawn both ways. (Virtua Fighter 4's mirror on stage 20
// lost a pixel of a shadow in 2 of 4,459 pictures: a volume's last triangle can take in a pixel far from it)
// Then the same from the games' own side: lists of parameters as the tile accelerator is sent them, of every kind (sprites, strips,
// textures, two volumes, punch-through), read and drawn into video memory by the renderer whole and cut down. Its last line has a
// sum of all those pictures, to hold one version of the renderer against another
//   kept_tiles_test [SCENES [FIRST SEED]]
#include "../machine/pvr.h"
#include "../video/board_raster.h"
#include "../video/soft_render.h"

#include <algorithm>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <random>
#include <vector>

using namespace naomicomp;
using namespace naomicomp::ta;

namespace {
constexpr int kColumns = 20, kRows = 15, kKeptColumns = 16, kKeptRows = 8;

struct Maker {
    std::mt19937 random;
    float Between(float low, float high) {
        return low + (high - low) * static_cast<float>(random() >> 8) / 16777216.0f;
    }
    // A corner: anywhere, or by the kept part's edges, where a polygon is just in it or just not
    void Place(Vertex &v, float x, float y, float size) {
        v.x = x + Between(-size, size), v.y = y + Between(-size, size), v.z = Between(0.05f, 1.0f);
    }
    void Triangle3(Vertex *v) {
        const unsigned where = random() % 4;
        const float x = where == 0 ? kKeptColumns * 32.0f + Between(-3, 3) : Between(-40, 680);
        const float y = where == 1 ? kKeptRows * 32.0f + Between(-3, 3) : Between(-40, 520);
        const float size = random() % 3 ? Between(1, 60) : Between(60, 500);
        for (int i = 0; i < 3; i++) {
            Place(v[i], x, y, size);
        }
        if (random() % 3 == 0) { // (a thin one: its third corner nearly on the line between the others)
            const float t = Between(-1, 2);
            v[2].x = v[0].x + (v[1].x - v[0].x) * t + Between(-0.05f, 0.05f), v[2].y = v[0].y + (v[1].y - v[0].y) * t + Between(-0.05f, 0.05f);
        }
    }
    // Past the kept part, with no size to speak of: the third corner halfway between the others, as Virtua Fighter 4 ends its
    // volumes. Its edges are one line, on and on, and the chip's short numbers have a pixel here and there inside all three
    void Line(Vertex *v) {
        const bool below = random() % 2;
        const float along = Between(0, below ? kKeptColumns * 32.0f : kKeptRows * 32.0f), past = Between(0, 60), length = Between(1, 10), lean = Between(-3, 3);
        const float edge = (below ? kKeptRows : kKeptColumns) * 32.0f + past;
        v[0].x = below ? along : edge, v[0].y = below ? edge : along, v[0].z = Between(0.3f, 1.5f);
        v[1].x = below ? along + lean : edge + length, v[1].y = below ? edge + length : along + lean, v[1].z = v[0].z + Between(-0.001f, 0.001f);
        v[2].x = (v[0].x + v[1].x) / 2, v[2].y = (v[0].y + v[1].y) / 2, v[2].z = (v[0].z + v[1].z) / 2;
    }
};

uint32_t Bits(float f) {
    return std::bit_cast<uint32_t>(f);
}

// A scene as a game sends it: list after list, each polygon's header and its strips
std::vector<uint32_t> Lists(Maker &make) {
    std::vector<uint32_t> out;
    auto chance = [&](unsigned one) { return make.random() % one == 0; };
    auto colour = [&] { return static_cast<uint32_t>(make.random()); };
    for (const uint32_t list : {0u, 1u, 2u, 3u, 4u}) {
        if (list && chance(3)) {
            continue;
        }
        const int count = list == 1 || list == 3 ? 1 + static_cast<int>(make.random() % 4) : 3 + static_cast<int>(make.random() % 25);
        for (int i = 0; i < count; i++) {
            if (chance(12)) { // (a clip, in tiles)
                const uint32_t x = make.random() % 12, y = make.random() % 8;
                out.insert(out.end(), {1u << 29, 0, 0, 0, x, y, x + make.random() % 12, std::min<uint32_t>(y + make.random() % 8, 15)});
            }
            const uint32_t clip = chance(6) ? 1u << 23 | (2 + make.random() % 2) << 16 : 1u << 23;
            if (list == 1 || list == 3) {
                const int sides = 1 + static_cast<int>(make.random() % 8);
                for (int k = 0; k < sides; k++) {
                    const bool last = k + 1 == sides;
                    if (k == 0 || last) {
                        out.insert(out.end(), {4u << 29 | list << 24 | clip, last ? (chance(4) ? 2u << 29 : 1u << 29) : 0, 0, 0, 0, 0, 0, 0});
                    }
                    Vertex v[3];
                    if (last && chance(2)) {
                        make.Line(v);
                    } else {
                        make.Triangle3(v);
                    }
                    out.push_back(7u << 29 | 1u << 28);
                    for (const Vertex &one : v) {
                        out.insert(out.end(), {Bits(one.x), Bits(one.y), Bits(one.z)});
                    }
                    out.insert(out.end(), 6, 0);
                }
                continue;
            }
            const bool sprite = chance(6), texture = chance(2), offset = texture && chance(2), volume = !sprite && list != 4 && chance(6), uv16 = texture && (sprite || chance(3));
            const uint32_t how = sprite ? 0 : volume ? (chance(2) ? 0 : 2) : make.random() % 4;
            const uint32_t pcw = (sprite ? 5u : 4u) << 29 | list << 24 | clip | (chance(3) ? 0 : 1u << 7) | (volume ? 1u << 6 : 0) | how << 4 | (texture ? 8u : 0) | (offset ? 4u : 0) |
                                 (chance(4) ? 0 : 2u) | (uv16 ? 1u : 0);
            const uint32_t isp = (list == 0 ? 6u : 4u + make.random() % 3) << 29 | (chance(3) ? (2 + make.random() % 2) << 27 : 0) | (texture ? 1u << 25 : 0);
            auto tsp = [&] {
                return (list == 2 ? 0x94000000u : 0x20000000u) | 2u << 22 | (chance(2) ? 1u << 20 : 0) | (colour() & 0x0007E000u) | (colour() & 0xC0u) | (colour() & 0x1Bu);
            };
            auto tcw = [&] { return (make.random() % 3) << 27 | (chance(3) ? 1u << 26 : chance(3) ? 1u << 31 : 0) | (colour() & 0x1FFFFu); };
            out.insert(out.end(), {pcw, isp, tsp(), tcw()});
            if (sprite) {
                out.insert(out.end(), {colour(), colour(), 0, 0});
            } else if (volume) {
                out.insert(out.end(), {tsp(), tcw(), 0, 0});
            } else if (how == 2 && !offset) {
                for (int k = 0; k < 4; k++) {
                    out.push_back(Bits(make.Between(0, 1)));
                }
            } else {
                out.insert(out.end(), 4, 0);
            }
            if (how == 2 && (offset || volume)) {
                for (int k = 0; k < 8; k++) {
                    out.push_back(Bits(make.Between(0, 1)));
                }
            }
            for (int strips = 1 + static_cast<int>(make.random() % 3); strips > 0; strips--) {
                Vertex v[3];
                make.Triangle3(v);
                if (sprite) {
                    out.push_back(7u << 29 | 1u << 28);
                    for (const Vertex &one : v) {
                        out.insert(out.end(), {Bits(one.x), Bits(one.y), Bits(one.z)});
                    }
                    out.insert(out.end(), {Bits(v[0].x + v[2].x - v[1].x), Bits(v[0].y + v[2].y - v[1].y), 0, colour() & 0x3FFF3FFFu, colour() & 0x3FFF3FFFu, colour() & 0x3FFF3FFFu});
                    continue;
                }
                const int corners = 3 + static_cast<int>(make.random() % 8);
                for (int k = 0; k < corners; k++) {
                    Vertex &one = v[k % 3];
                    if (k >= 3) {
                        make.Place(one, v[(k + 2) % 3].x, v[(k + 2) % 3].y, 60);
                    }
                    const uint32_t x = chance(200) ? 0x7F800000u : Bits(one.x);
                    out.insert(out.end(), {7u << 29 | (k + 1 == corners ? 1u << 28 : 0), x, Bits(one.y), Bits(one.z)});
                    const bool wide = texture && (how == 1 || volume);
                    auto place = [&] { return uv16 ? colour() & 0x3FFF3FFFu : Bits(make.Between(-1, 3)); };
                    auto shade = [&] { return how == 0 ? colour() : Bits(make.Between(0, 1)); };
                    if (texture) {
                        out.insert(out.end(), {place(), Bits(make.Between(-1, 3)), shade(), shade()});
                    } else {
                        out.insert(out.end(), {shade(), shade(), shade(), shade()});
                    }
                    if (wide && volume) {
                        out.insert(out.end(), {place(), Bits(make.Between(-1, 3)), shade(), shade(), 0, 0, 0, 0});
                    } else if (wide) {
                        for (int n = 0; n < 8; n++) {
                            out.push_back(Bits(make.Between(0, 1)));
                        }
                    }
                }
            }
        }
        out.insert(out.end(), 8, 0); // (the list's end)
    }
    return out;
}

// Those lists drawn into video memory by the renderer, whole and cut down: how many come out otherwise
int Sent(Pvr &pvr, int scenes, unsigned first, uint64_t &sum, int &inKept) {
    std::mt19937 texels(1);
    for (uint32_t i = 0; i < 0x100000; i++) { // (what the textures are read from)
        pvr.vram[i] = static_cast<uint8_t>(texels());
    }
    constexpr uint32_t kTo = 0xA00000;
    pvr.regs[0x060 >> 2] = 0x01000000u | kTo, pvr.regs[0x048 >> 2] = 6, pvr.regs[0x04C >> 2] = kKeptColumns * 32 * 4 / 8;
    pvr.regs[0x068 >> 2] = (kKeptColumns * 32 - 1) << 16, pvr.regs[0x06C >> 2] = (kKeptRows * 32 - 1) << 16;
    pvr.regs[0x0F4 >> 2] = 0x400, pvr.regs[0x13C >> 2] = (kRows - 1) << 16 | (kColumns - 1), pvr.regs[0x11C >> 2] = 0x80;
    SoftRenderer renderer;
    int wrong = 0;
    std::vector<uint8_t> empty;
    const size_t size = kKeptColumns * 32 * 4 * kKeptRows * 32;
    for (int n = 0; n < scenes; n++) {
        Maker make{std::mt19937(first + static_cast<unsigned>(n))};
        pvr.regs[0x074 >> 2] = n % 3 ? 0x180 : 0; // (inside a volume: half as bright, or the second colours)
        pvr.renderData = Lists(make);
        renderer.allTiles = true;
        renderer.Render(pvr);
        const std::vector<uint8_t> whole(&pvr.vram[kTo], &pvr.vram[kTo] + size);
        std::fill_n(&pvr.vram[kTo], size, uint8_t{0});
        renderer.allTiles = false;
        renderer.Render(pvr);
        const std::vector<uint8_t> kept(&pvr.vram[kTo], &pvr.vram[kTo] + size);
        if (whole != kept && wrong++ < 5) {
            const size_t at = static_cast<size_t>(std::mismatch(whole.begin(), whole.end(), kept.begin()).first - whole.begin()) / 4;
            printf("lists %u: other bytes in the kept part, the first at %zu, %zu\n", first + static_cast<unsigned>(n), at % (kKeptColumns * 32), at / (kKeptColumns * 32));
        }
        for (const uint8_t byte : kept) {
            sum = (sum ^ byte) * 1099511628211ull;
        }
        inKept += static_cast<int>(renderer.Polygons());
    }
    return wrong;
}
} // namespace

int main(int argc, char **argv) {
    const int scenes = argc > 1 ? atoi(argv[1]) : 2000;
    const unsigned first = argc > 2 ? static_cast<unsigned>(atoi(argv[2])) : 1;
    auto pvr = std::make_unique<Pvr>();
    // The region array as the games write it: a tile after the other, down each column
    uint32_t at = 0x100000;
    pvr->regs[0x02C >> 2] = at;
    for (int x = 0; x < kColumns; x++) {
        for (int y = 0; y < kRows; y++) {
            const uint32_t word = static_cast<uint32_t>(x) << 2 | static_cast<uint32_t>(y) << 8 | (x == kColumns - 1 && y == kRows - 1 ? 0x80000000u : 0);
            std::memcpy(&pvr->vram[Pvr::Map32(at)], &word, 4);
            at += 20;
        }
    }
    pvr->regs[0x074 >> 2] = 0x180; // (inside a volume: half as bright)
    int wrong = 0, shadowed = 0;
    BoardRaster whole, kept;
    whole.threads = kept.threads = 1;
    for (int n = 0; n < scenes; n++) {
        Maker make{std::mt19937(first + static_cast<unsigned>(n))};
        Scene scene(*pvr);
        Scene bounds(*pvr); // (what Parse leaves out for a kept part)
        bounds.right = kKeptColumns * 32, bounds.bottom = kKeptRows * 32;
        Params &p = scene.params.emplace_back();
        p.isp = 6u << 29, p.tsp = 0x20800000; // (nearer or as near; its own colour alone)
        std::vector<Triangle> less;
        const int polygons = 5 + static_cast<int>(make.random() % 60), volumes = 1 + static_cast<int>(make.random() % 8);
        for (int i = 0; i < polygons; i++) {
            Triangle &t = scene.lists[0].emplace_back();
            make.Triangle3(t.v);
            for (Vertex &v : t.v) {
                v.base = {make.Between(0, 1), make.Between(0, 1), make.Between(0, 1), 1};
            }
            t.word = static_cast<uint32_t>(i * 64), t.shadow = make.random() % 4 != 0;
            if (!bounds.Outside({&t.v[0], &t.v[1], &t.v[2]})) {
                less.push_back(t);
            }
        }
        for (int i = 0; i < volumes; i++) {
            const int sides = 1 + static_cast<int>(make.random() % 8);
            for (int k = 0; k < sides; k++) {
                VolumeTriangle &v = scene.volumes[0].emplace_back();
                if (k + 1 == sides && make.random() % 2) {
                    make.Line(v.v);
                } else {
                    make.Triangle3(v.v);
                }
                v.volume = static_cast<uint32_t>(i + 1);
                v.isp = k + 1 < sides ? 0 : make.random() % 4 ? 1u << 29 : 2u << 29;
            }
        }
        whole.Draw(scene, kColumns, kRows);
        scene.lists[0] = std::move(less);
        kept.wholeColumns = kColumns, kept.wholeRows = kRows;
        kept.Draw(scene, kKeptColumns, kKeptRows);
        int other = 0, otherX = 0, otherY = 0;
        for (int y = 0; y < kKeptRows * 32; y++) {
            for (int x = 0; x < kKeptColumns * 32; x++) {
                if (whole.colour[static_cast<size_t>(y) * whole.width + x] != kept.colour[static_cast<size_t>(y) * kept.width + x] && !other++) {
                    otherX = x, otherY = y;
                }
            }
        }
        if (other && wrong++ < 5) {
            printf("scene %u: %d pixels of the kept part are other ones, the first at %d, %d\n", first + static_cast<unsigned>(n), other, otherX, otherY);
        }
        // (that the volumes do something: the same scene without them)
        scene.volumes[0].clear();
        const std::vector<uint32_t> with = kept.colour;
        kept.Draw(scene, kKeptColumns, kKeptRows);
        shadowed += with != kept.colour;
    }
    printf("%d scenes, %d with shadows in the kept part: %d of them other than in the whole picture\n", scenes, shadowed, wrong);
    uint64_t sum = 14695981039346656037ull;
    int inKept = 0;
    const int lists = std::max(1, scenes / 4), others = Sent(*pvr, lists, first, sum, inKept);
    printf("%d scenes sent as lists, %d polygons in the kept part: %d of them other than in the whole picture; the pictures' sum %016llX\n", lists, inKept, others,
           static_cast<unsigned long long>(sum));
    return wrong || others || shadowed < scenes / 4 || inKept < lists * 5;
}
