// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The picture (video/board_raster.h) against a Dreamcast's: scenes kept as video memory and registers, each drawn by the
// board's rules and then as a GPU would, and both compared with what a console's frame buffer held (skmp's
// polly2-rtl-data, not part of this repository; docs/PICTURE.md unpacks them).
//   board_pixels VRAM REGS CONSOLE.bmp [OUT.ppm]
#include "../machine/pvr.h"
#include "../video/board_raster.h"

#include <ctime>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <string>

using namespace naomicomp;
using namespace naomicomp::ta;

namespace {
std::vector<uint8_t> ReadFile(const std::string &path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

struct Dump {
    std::vector<uint8_t> vram; // (32-bit order)
    uint32_t Word(uint32_t a) const {
        uint32_t v;
        std::memcpy(&v, &vram[a & 0x7FFFFC], 4);
        return v;
    }
};

// A polygon's triangle or quad at `at`: one entry of its list
void Add(const Dump &d, Scene &scene, std::map<std::pair<uint32_t, int>, uint32_t> &params, uint32_t at, unsigned skip, unsigned first, bool quad, bool shadow,
         bool two, std::vector<Triangle> &out) {
    const uint32_t order = (at & 0x7FFFFF) * 8 + first; // (where it is in the parameters)
    Inside inside;
    const uint32_t isp = d.Word(at), tsp = d.Word(at + 4), tcw = d.Word(at + 8);
    const auto [it, fresh] = params.try_emplace({at, two}, static_cast<uint32_t>(scene.params.size()));
    if (fresh) {
        Params p;
        p.isp = isp, p.tsp = tsp, p.tcw = tcw;
        p.texture = isp & (1u << 25);
        p.offset = p.texture && (isp & (1u << 24));
        p.gouraud = isp & (1u << 23);
        if (p.texture) {
            p.tex = scene.MakeTexture(tsp, tcw);
        }
        scene.params.push_back(p);
    }
    const Params &p = scene.params[it->second];
    Vertex v[4];
    inside.tsp = d.Word(at + 12), inside.tcw = d.Word(at + 16);
    for (unsigned i = 0; i < (quad ? 4u : 3u); i++) {
        uint32_t w = at + (two ? 20 : 12) + (first + i) * (3 + skip * (two ? 2 : 1)) * 4;
        v[i].x = F(d.Word(w)), v[i].y = F(d.Word(w + 4)), v[i].z = F(d.Word(w + 8));
        w += 12;
        auto rest = [&](Vertex &to) {
            if (p.texture) {
                if (isp & (1u << 22)) {
                    to.u = F(d.Word(w) & 0xFFFF0000u), to.v = F(d.Word(w) << 16);
                    w += 4;
                } else {
                    to.u = F(d.Word(w)), to.v = F(d.Word(w + 4));
                    w += 8;
                }
            }
            to.base = Unpack(d.Word(w));
            w += 4;
            if (p.offset) {
                to.offset = Unpack(d.Word(w));
                w += 4;
            }
        };
        rest(v[i]);
        if (two && i < 3) {
            rest(inside.v[i]);
        }
    }
    const size_t before = out.size();
    if (quad) {
        v[3].z = v[0].z + v[2].z - v[1].z, v[3].u = v[0].u + v[2].u - v[1].u, v[3].v = v[0].v + v[2].v - v[1].v;
        for (int i : {0, 1, 3}) {
            v[i].base = v[2].base, v[i].offset = v[2].offset;
        }
        out.push_back({{v[0], v[1], v[2]}, it->second, order});
        out.push_back({{v[0], v[2], v[3]}, it->second, order});
    } else {
        Triangle t{{v[0], v[1], v[2]}, it->second, order};
        if (first & 1) {
            std::swap(t.v[0], t.v[1]), std::swap(inside.v[0], inside.v[1]);
        }
        out.push_back(t);
    }
    if (two) {
        scene.insides.push_back(inside);
    }
    for (size_t i = before; i < out.size(); i++) {
        out[i].shadow = shadow;
        out[i].inside = two ? static_cast<uint32_t>(scene.insides.size() - 1) : 0;
    }
}
} // namespace

int main(int argc, char **argv) {
    if (argc < 4) {
        fprintf(stderr, "board_pixels VRAM REGS CONSOLE.bmp [OUT.ppm]\n");
        return 2;
    }
    Dump d{ReadFile(argv[1])};
    const std::vector<uint8_t> regs = ReadFile(argv[2]), bmp = ReadFile(argv[3]);
    if (d.vram.size() < 0x800000 || regs.size() < 0x2000 || bmp.size() < 54) {
        fprintf(stderr, "cannot read the scene\n");
        return 1;
    }
    auto pvr = std::make_unique<Pvr>();
    std::memcpy(pvr->regs.data(), regs.data(), 0x2000);
    for (uint32_t o = 0; o < 0x800000; o += 4) {
        // (the console's two banks are 4 MB each, the board's 8: the textures where the console has them, and what the
        // renderer reads through the 32-bit area where the board would)
        std::memcpy(&pvr->vram[(o & 0x3FFFFC) << 1 | (o >> 22) << 2], &d.vram[o], 4);
        if (o >= 0x400000) {
            std::memcpy(&pvr->vram[Pvr::Map32(o)], &d.vram[o], 4);
        }
    }
    auto reg = [&](uint32_t r) { return pvr->regs[r >> 2]; };
    Scene scene(*pvr);
    std::map<std::pair<uint32_t, int>, uint32_t> params;
    std::map<std::pair<uint32_t, uint32_t>, uint32_t> numbers[5]; // (a triangle by where its parameters are: its number)
    const bool sent = std::getenv("TA");
    const bool darker = reg(0x074) & 0x100;
    const uint32_t backgroundTag = reg(kIspBackgroundTag), paramBase = reg(0x020) & 0xF00000;
    scene.backgroundOrder = (((paramBase + ((backgroundTag & 0xFFFFF8) >> 1)) & 0x7FFFFF) * 8 + (backgroundTag & 7)) + 1;
    uint32_t volumesSeen = 0;
    uint32_t at = reg(0x02C) & 0xFFFFFC;
    const bool six = reg(0x07C) & (1u << 21);
    int tilesX = 0, tilesY = 0;
    unsigned regionEntries = 0;
    for (unsigned guard = 0; guard < 4096; guard++) {
        const uint32_t control = d.Word(at);
        regionEntries++;
        tilesX = std::max(tilesX, static_cast<int>((control >> 2) & 63) + 1), tilesY = std::max(tilesY, static_cast<int>((control >> 8) & 63) + 1);
        RegionEntry &region = scene.entries.emplace_back();
        region.x = (control >> 2) & 63, region.y = (control >> 8) & 63;
        region.control = six ? control : (control & ~(1u << 29)) | (reg(kIspFeedCfg) & 1) << 29;
        for (unsigned l = 0; l < (six ? 5u : 4u); l++) {
            uint32_t p = d.Word(at + 4 + l * 4);
            if (p >> 31) {
                continue;
            }
            region.has |= 1u << l;
            p &= 0xFFFFFC;
            for (unsigned steps = 0; steps < 20000; steps++, p += 4) {
                const uint32_t w = d.Word(p);
                if ((w >> 29) == 7) {
                    if (w & (1u << 28)) {
                        break;
                    }
                    p = (w & 0xFFFFFC) - 4;
                    continue;
                }
                const uint32_t from = (reg(0x020) & 0xF00000) + (w & 0x1FFFFF) * 4;
                const unsigned skip = (w >> 21) & 7;
                const bool shadow = w & (1u << 24), two = shadow && !darker;
                if (l == 1 || l == 3) {
                    for (unsigned i = 0; i <= ((w >> 25) & 15); i++) { // (triangle arrays: three words and three corners)
                        const uint32_t where = from + i * 48;
                        const auto [it, fresh] = numbers[l].try_emplace({where, 0}, static_cast<uint32_t>(scene.volumes[l == 3].size()));
                        if (fresh) {
                            VolumeTriangle t;
                            t.isp = d.Word(where);
                            for (uint32_t k = 0; k < 3; k++) {
                                t.v[k].x = F(d.Word(where + 12 + k * 12)), t.v[k].y = F(d.Word(where + 16 + k * 12)), t.v[k].z = F(d.Word(where + 20 + k * 12));
                            }
                            scene.AddVolume(l == 3, t);
                            volumesSeen++;
                        }
                        region.lists[l].push_back(it->second);
                    }
                    continue;
                }
                auto add = [&](uint32_t where, uint32_t first, bool isQuad) {
                    const auto [it, fresh] = numbers[l].try_emplace({where, first}, static_cast<uint32_t>(scene.lists[l].size()));
                    if (fresh) {
                        Add(d, scene, params, where, skip, first, isQuad, shadow, two, scene.lists[l]);
                    }
                    region.lists[l].push_back(it->second);
                };
                if (!(w >> 31)) {
                    for (unsigned i = 0; i < 6; i++) {
                        if (w & (1u << (30 - i))) {
                            add(from, i, false);
                        }
                    }
                } else {
                    const bool quad = (w >> 29) == 5;
                    for (unsigned i = 0; i <= ((w >> 25) & 15); i++) {
                        add(from + i * ((two ? 20 : 12) + (quad ? 4 : 3) * (3 + skip * (two ? 2 : 1)) * 4), 0, quad);
                    }
                }
            }
        }
        at += six ? 24 : 20;
        if (control >> 31) {
            break;
        }
    }
    if (sent) { // (a file of tests/emulators/make_scene.py's: the polygons as a game sends them, and where the board puts them)
        const std::vector<uint8_t> bytes = ReadFile(std::getenv("TA"));
        std::vector<uint32_t> words(bytes.size() / 4);
        std::memcpy(words.data(), bytes.data(), words.size() * 4);
        for (auto &list : scene.lists) {
            list.clear();
        }
        for (auto &list : scene.volumes) {
            list.clear();
        }
        scene.entries.clear(), scene.params.clear();
        scene.backgroundOrder = 0;
        scene.Parse(words);
    }
    if (const char *spot = std::getenv("SPOT")) { // (x,y: the polygons over it)
        const float x = static_cast<float>(atoi(spot)), y = static_cast<float>(atoi(std::strchr(spot, ',') + 1));
        for (int l : {0, 2, 4}) {
            for (const Triangle &t : scene.lists[l]) {
                const auto [x0, x1] = std::minmax({t.v[0].x, t.v[1].x, t.v[2].x});
                const auto [y0, y1] = std::minmax({t.v[0].y, t.v[1].y, t.v[2].y});
                if (x >= x0 && x <= x1 && y >= y0 && y <= y1) {
                    const Params &p = scene.params[t.params];
                    printf("list %d word %u isp %08X tsp %08X tcw %08X:", l, t.word, p.isp, p.tsp, p.tcw);
                    for (const Vertex &v : t.v) {
                        printf(" (%.9g %.9g %.9g  %g %g  a%g)", v.x, v.y, v.z, v.u, v.v, v.base.a);
                    }
                    printf("\n");
                }
            }
        }
    }
    const uint32_t start = bmp[10] | bmp[11] << 8 | bmp[12] << 16;
    int32_t w, h;
    std::memcpy(&w, &bmp[18], 4);
    std::memcpy(&h, &bmp[22], 4);
    const int bytes = bmp[28] / 8;
    const size_t pitch = (static_cast<size_t>(w) * bytes + 3) & ~size_t{3};
    const int rows = std::abs(h);
    auto console = [&](int x, int y) {
        const uint8_t *p = &bmp[start + (h > 0 ? rows - 1 - y : y) * pitch + static_cast<size_t>(x) * bytes];
        return static_cast<uint32_t>(p[2] << 16 | p[1] << 8 | p[0]);
    };
    // (outside the frame buffer's clip nothing is written: what was in video memory, in the one format met there)
    auto before = [&](int x, int y) {
        const uint32_t at = (reg(0x060) & 0xFFFFFC) + static_cast<uint32_t>(y) * reg(0x04C) * 8 + static_cast<uint32_t>(x) * 2;
        const uint32_t v = (d.Word(at & ~3u) >> ((at & 2) * 8)) & 0xFFFF, r = v >> 11, g = (v >> 5) & 63, b = v & 31;
        return (reg(kFbWCtrl) & 7) == 1 ? (r << 3 | r >> 2) << 16 | (g << 2 | g >> 4) << 8 | (b << 3 | b >> 2) : 0u;
    };
    // What the scene asks for, in the few words that tell which rules it needs
    unsigned mipmaps = 0, yuv = 0, bump = 0, strided = 0, fog = 0, clamp = 0, second = 0, supersample = 0;
    for (const Params &p : scene.params) {
        mipmaps += p.texture && (p.tcw >> 31), yuv += p.texture && p.tex.format == 3, bump += p.texture && p.tex.format == 4;
        strided += p.texture && !p.tex.twiddled, fog += ((p.tsp >> 22) & 3) != 2, clamp += (p.tsp >> 21) & 1;
        second += ((p.tsp >> 24) & 3) != 0, supersample += (p.tsp >> 12) & 1;
    }
    printf("%s: %zu opaque, %zu punch-through, %zu translucent; FB_W_CTRL %X SCALER_CTL %X SOF1 %X/%X, %d x %d tiles, %u entries, %zu volume triangles\n", argv[1], scene.lists[0].size(),
           scene.lists[4].size(), scene.lists[2].size(), reg(kFbWCtrl), reg(0x0F4), reg(0x060), reg(0x050), tilesX, tilesY, regionEntries, static_cast<size_t>(volumesSeen));
    printf("  of %zu: mipmaps %u, YUV %u, bump %u, strided %u, fog %u, clamp %u, second buffer %u, supersampled %u; sort %s\n", scene.params.size(), mipmaps, yuv, bump,
           strided, fog, clamp, second, supersample, (reg(kIspFeedCfg) & 1) ? "off" : "on");
    for (const bool whole : {true, false}) {
        if (!whole && std::getenv("BOARD_ONLY")) {
            break;
        }
        BoardRaster raster;
        raster.whole = whole;
        if (const char *threads = std::getenv("THREADS")) {
            raster.threads = static_cast<unsigned>(atoi(threads));
        }
        // (twice: the first reads the textures out)
        std::vector<uint32_t> meanwhile;
        {
            // (the board goes on while the threads draw: nothing it does to its memories then may show)
            raster.Start(scene, tilesX, tilesY);
            const std::vector<uint8_t> vram = scene.pvr.vram;
            const auto regs = scene.pvr.regs;
            std::fill(scene.pvr.vram.begin(), scene.pvr.vram.end(), uint8_t{0xA5});
            scene.pvr.regs.fill(0x5A5A5A5A);
            raster.Finish();
            meanwhile = raster.colour;
            scene.pvr.vram = vram;
            scene.pvr.regs = regs;
        }
        const int times = std::getenv("TIMES") ? atoi(std::getenv("TIMES")) : 1;
        const std::clock_t begin = std::clock(); // (all its threads' time)
        std::vector<double> waits;               // (and how long each picture took)
        for (int i = 0; i < times; i++) {
            const auto from = std::chrono::steady_clock::now();
            raster.Draw(scene, tilesX, tilesY);
            waits.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count());
        }
        std::sort(waits.begin(), waits.end());
        if (whole && times && meanwhile != raster.colour) {
            printf("THE PICTURE CHANGES WITH THE BOARD'S MEMORIES WHILE IT IS DRAWN\n");
            return 1;
        }
        const double took = static_cast<double>(std::clock() - begin) * 1000.0 / CLOCKS_PER_SEC / times;
        if (whole || std::getenv("SCALE_BOTH")) {
            raster.Scale(reg(0x0F4), reg(0x118));
        }
        uint64_t same = 0, close = 0, total = 0, sum = 0;
        std::vector<uint8_t> picture;
        int wrong = 0;
        for (int y = 0; y < std::min(rows, raster.height); y++) {
            for (int x = 0; x < std::min(w, raster.width); x++) {
                const bool written = x >= static_cast<int>(reg(0x068) & 0x7FF) && x <= static_cast<int>((reg(0x068) >> 16) & 0x7FF) && y >= static_cast<int>(reg(0x06C) & 0x3FF) && y <= static_cast<int>((reg(0x06C) >> 16) & 0x3FF);
                const uint32_t ours = written ? BoardRaster::Stored(raster.colour[static_cast<size_t>(y) * raster.width + x], x, y, reg(kFbWCtrl), whole) : before(x, y), theirs = console(x, y);
                int most = 0;
                for (unsigned s = 0; s < 24; s += 8) {
                    const int apart = std::abs(static_cast<int>((ours >> s) & 0xFF) - static_cast<int>((theirs >> s) & 0xFF));
                    most = std::max(most, apart);
                    sum += static_cast<uint64_t>(apart);
                }
                if (most && whole && std::getenv("WRONG") && wrong++ < atoi(std::getenv("WRONG"))) {
                    printf("  %d,%d: %06X, the console's %06X\n", x, y, ours & 0xFFFFFF, theirs);
                }
                same += most == 0, close += most <= 8, total++;
                for (int s : {16, 8, 0}) {
                    picture.push_back(static_cast<uint8_t>(ours >> s));
                }
            }
        }
        printf("  %-12s %6.2f%% of pixels the console's exactly (%llu not), %6.2f%% within 8 of 255; %.3f a channel on average; %.1f ms of CPU, %.1f ms to wait (the slowest %.1f)\n", whole ? "board rules" : "as a GPU",
               100.0 * static_cast<double>(same) / static_cast<double>(total), static_cast<unsigned long long>(total - same), 100.0 * static_cast<double>(close) / static_cast<double>(total),
               static_cast<double>(sum) / static_cast<double>(total) / 3, took, waits[waits.size() / 2], waits.back());
        if (argc > 4) {
            std::ofstream out(std::string(argv[4]) + (whole ? ".board.ppm" : ".gpu.ppm"), std::ios::binary);
            out << "P6\n" << std::min(w, raster.width) << " " << std::min(rows, raster.height) << "\n255\n";
            out.write(reinterpret_cast<const char *>(picture.data()), static_cast<std::streamsize>(picture.size()));
        }
    }
    return 0;
}
