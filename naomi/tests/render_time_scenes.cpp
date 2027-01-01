// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The render time model (machine/render_time.h) against a Dreamcast: scenes kept as video memory and registers (skmp's
// polly2-rtl-data, not part of this repository), each with the time a console took over it. For each scene the model's
// time, the console's and the difference; then the average one.
//   render_time_scenes FOLDER      (rendertimes.txt, vram_<scene>.bin, pvr_regs_<scene>.bin)
#include "../machine/render_time.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>
#include <string>

using namespace naomicomp;

namespace {
std::vector<uint8_t> ReadFile(const std::string &path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

struct Dump {
    std::vector<uint8_t> vram, regs; // (video memory in 32-bit order)
    uint32_t Word(uint32_t a) const {
        uint32_t v;
        std::memcpy(&v, &vram[a & 0x7FFFFC], 4);
        return v;
    }
    float Float(uint32_t a) const {
        return std::bit_cast<float>(Word(a));
    }
    uint32_t Reg(uint32_t o) const {
        uint32_t v;
        std::memcpy(&v, &regs[o], 4);
        return v;
    }
};

// A primitive whose parameters are at `at`: its header, then corner `first` on
uint32_t MakePrim(RenderTime &model, const Dump &d, std::map<uint64_t, uint32_t> &known, uint32_t at, unsigned skip, bool volumes, unsigned first,
                  bool sprite, RenderTime::List list) {
    const uint64_t key = static_cast<uint64_t>(at) << 8 | first << 4 | (sprite ? 8 : 0) | list;
    if (const auto it = known.find(key); it != known.end()) {
        return it->second;
    }
    RenderTime::Prim p;
    p.isp = d.Word(at);
    const uint32_t tsp = d.Word(at + 4), tcw = d.Word(at + 8);
    const uint32_t header = volumes ? 20 : 12, stride = (3 + skip * (volumes ? 2 : 1)) * 4;
    p.corners = sprite ? 4 : 3;
    p.turned = first & 1;
    p.follows = first > 0;
    const bool texture = p.isp & (1u << 25), offset = p.isp & (1u << 24), gouraud = p.isp & (1u << 23), uv16 = p.isp & (1u << 22);
    float u[3] = {}, v[3] = {};
    bool seen = false;
    for (unsigned i = 0; i < p.corners; i++) {
        const uint32_t w = at + header + (first + i) * stride;
        p.x[i] = d.Float(w), p.y[i] = d.Float(w + 4), p.z[i] = d.Float(w + 8);
        if (texture && i < 3) {
            if (uv16) {
                u[i] = std::bit_cast<float>(d.Word(w + 12) & 0xFFFF0000u), v[i] = std::bit_cast<float>(d.Word(w + 12) << 16);
            } else {
                u[i] = d.Float(w + 12), v[i] = d.Float(w + 16);
            }
            if (offset && (gouraud || i == 2)) {
                seen |= d.Word(w + 12 + (uv16 ? 4 : 8) + 4) != 0;
            }
        }
    }
    unsigned step = 16;
    if (texture) {
        const float w = static_cast<float>(8u << ((tsp >> 3) & 7)), h = static_cast<float>(8u << (tsp & 7));
        const float xy = std::fabs((p.x[1] - p.x[0]) * (p.y[2] - p.y[0]) - (p.x[2] - p.x[0]) * (p.y[1] - p.y[0]));
        const float uv = std::fabs((u[1] - u[0]) * (v[2] - v[0]) - (u[2] - u[0]) * (v[1] - v[0])) * w * h;
        step = xy > 0 && std::isfinite(uv / xy) ? static_cast<unsigned>(std::min(std::sqrt(uv / xy), 8.0f) * 16) : 16;
    }
    RenderTime::Costs(p, tsp, tcw, d.Reg(0x108), seen, step, list);
    model.prims.push_back(p);
    return known[key] = static_cast<uint32_t>(model.prims.size() - 1);
}

void ReadList(RenderTime &model, const Dump &d, std::map<uint64_t, uint32_t> &known, uint32_t at, RenderTime::List list, std::vector<uint32_t> &out) {
    const uint32_t base = d.Reg(0x020) & 0xF00000;
    for (unsigned guard = 0; guard < 20000; guard++, at += 4) {
        uint32_t w = d.Word(at);
        if ((w >> 29) == 7) {
            if (w & (1u << 28)) {
                return;
            }
            at = (w & 0xFFFFFC) - 4;
            continue;
        }
        const uint32_t param = base + (w & 0x1FFFFF) * 4;
        const unsigned skip = (w >> 21) & 7;
        const bool volumes = ((w >> 24) & 1) && !(d.Reg(0x074) & 0x100);
        if (!(w >> 31)) {
            for (unsigned i = 0; i < 6; i++) {
                if (w & (1u << (30 - i))) {
                    out.push_back(MakePrim(model, d, known, param, skip, volumes, i, false, list));
                }
            }
        } else if ((w >> 29) == 4 || (w >> 29) == 5) {
            const bool sprite = (w >> 29) == 5;
            const unsigned count = ((w >> 25) & 15) + 1, corners = sprite ? 4 : 3;
            const uint32_t stride = (volumes ? 20 : 12) + corners * (3 + skip * (volumes ? 2 : 1)) * 4;
            const bool volumeList = list == RenderTime::kOpaqueVolume || list == RenderTime::kTranslucentVolume;
            for (unsigned i = 0; i < count; i++) {
                out.push_back(volumeList ? 0 : MakePrim(model, d, known, param + i * stride, skip, volumes, 0, sprite, list));
            }
        }
    }
}
} // namespace

int main(int argc, char **argv) {

    if (argc < 2) {
        fprintf(stderr, "render_time_scenes FOLDER\n");
        return 2;
    }
    const std::string folder = argv[1];
    std::ifstream in(folder + "/rendertimes.txt");
    std::string line;
    double sum = 0, signedSum = 0, fixed = 0, flycast = 0, mame = 0, time = 0;
    unsigned count = 0;
    printf("%-18s %8s %8s %7s  %7s %7s %7s %6s %6s %5s\n", "scene", "console", "model", "diff", "isp", "tsp", "write", "prims", "tiles", "ms");
    while (std::getline(in, line)) {
        std::istringstream s(line);
        std::string name, status;
        double us = 0, isp, tsp, video;
        if (line.empty() || line[0] == '#' || !(s >> name >> us >> isp >> tsp >> video >> status) || status != "ok") {
            continue;
        }
        Dump d{ReadFile(folder + "/vram_" + name + ".bin"), ReadFile(folder + "/pvr_regs_" + name + ".bin")};
        if (d.vram.size() < 0x800000 || d.regs.size() < 0x2000) {
            printf("%-18s (no dump)\n", name.c_str());
            continue;
        }
        RenderTime model;
        std::map<uint64_t, uint32_t> known;
        std::vector<RenderTime::Tile> tiles;
        uint32_t at = d.Reg(0x02C) & 0xFFFFFC;
        const bool six = d.Reg(0x07C) & (1u << 21);
        for (unsigned guard = 0; guard < 4096; guard++) {
            const uint32_t control = d.Word(at);
            RenderTime::Tile t;
            t.x = (control >> 2) & 63, t.y = (control >> 8) & 63;
            t.keepDepth = control & (1u << 30);
            t.presorted = six ? control & (1u << 29) : d.Reg(0x098) & 1;
            t.noWriteOut = control & (1u << 28);
            for (unsigned l = 0; l < (six ? 5u : 4u); l++) {
                const uint32_t p = d.Word(at + 4 + l * 4);
                if (!(p >> 31)) {
                    ReadList(model, d, known, p & 0xFFFFFC, static_cast<RenderTime::List>(l), t.lists[l]);
                }
            }
            tiles.push_back(std::move(t));
            at += six ? 24 : 20;
            if (control >> 31) {
                break;
            }
        }
        model.backgroundDepth = std::bit_cast<float>(d.Reg(0x088) & ~15u);
        model.writeOut = RenderTime::WriteOutClocks(d.Reg(0x048));
        model.displayStall = 300;
        const auto begin = std::chrono::steady_clock::now();
        model.Start();
        for (const auto &t : tiles) {
            model.Add(t);
        }
        const RenderTime::Result r = model.Finish();
        const double took = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
        const double ours = static_cast<double>(r.tsp) / 100.0, error = (ours / us - 1) * 100;
        printf("%-18s %8.0f %8.0f %+6.1f%%  %7.0f %7.0f %7.0f %6zu %6zu %5.2f\n", name.c_str(), us, ours, error, model.sumIsp / 100.0, model.sumTsp / 100.0,
               model.sumWrite / 100.0, model.prims.size(), tiles.size(), took);
        sum += std::fabs(error), signedSum += error, fixed += std::fabs(4000 / us - 1) * 100, count++, time += took;
        // (what two emulators take, from their sources: Flycast's scheduleRenderDone (2.25 ms and half a microsecond a byte
        // of display list, 7.5 ms at most) and MAME's startrender_w (10 ms and a little for each polygon))
        const double bytes = static_cast<double>(model.prims.size()) * 32;
        flycast += std::fabs(std::min(2250 + bytes * 0.5, 7500.0) / us - 1) * 100;
        mame += std::fabs((10000 + static_cast<double>(model.prims.size()) * 0.125) / us - 1) * 100;
    }
    if (count) {
        printf("%u scenes, average difference: this model %.1f%% (mean %+.1f%%, %.2f ms a scene to work out); a fixed 4 ms %.1f%%; "
               "Flycast's rule %.1f%%; MAME's %.1f%%\n",
               count, sum / count, signedSum / count, time / count, fixed / count, flycast / count, mame / count);
    }
    return 0;
}
