// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// What our GPU charges for the screens ps1-tests' gpu/bandwidth draws, beside a real console's time (its psx.log).
#include "../../../boards/zn/gpu.h"

#include <cstdio>
#include <cmath>
#include <vector>

int main() {
    using W = std::vector<uint32_t>;
    const uint32_t size = 240u << 16 | 320;
    auto quad = [](uint32_t op, int x) {
        auto p = [x](int px, int py) { return (static_cast<uint32_t>(px + x) & 0xFFFF) | static_cast<uint32_t>(py) << 16; };
        return W{op << 24 | 0x808080, p(0, 0), p(320, 0), p(0, 240), p(320, 240)};
    };
    const W textured = {0x2D808080, 0, 0x40300000, 320, 0x011800FF, 240u << 16, 0xFF00, 240u << 16 | 320, 0xFFFF};
    const struct {
        const char *name;
        W words;
        int hblanks;
    } tests[] = {
        {"copy", {0x80000000, 0, 320, size}, 19132}, {"fill", {0x02123456, 0, size}, 1216}, {"rectangle", {0x60123456, 0, size}, 7603},
        {"rectangle blended", {0x62123456, 0, size}, 11455}, {"rectangle textured", {0x64808080, 0, 0x40300000, size}, 15138},
        {"quad", quad(0x28, 0), 7727}, {"quad blended", quad(0x2A, 0), 11648}, {"quad textured, 15 bits", textured, 39938},
        {"quad 1/4 off", quad(0x28, -80), 5845}, {"quad 1/2 off", quad(0x28, -160), 3968},
    };
    bool good = true;
    for (const auto &t : tests) {
        mare::zn::Gpu gpu;
        for (uint32_t w : W{0xE1000008, 0xE3000000, 0xE4000000 | 319 | 239 << 10}) {
            gpu.Command(w);
        }
        gpu.TakeCost();
        for (uint32_t w : t.words) {
            gpu.Command(w);
        }
        const double ours = static_cast<double>(gpu.TakeCost()), theirs = t.hblanks / 400.0 * 33868800 / 15734.26;
        const double off = 100 * (ours / theirs - 1);
        good = good && std::fabs(off) < 3;
        printf("%-24s console %7.0f ours %7.0f  %+.1f %%\n", t.name, theirs, ours, off);
    }
    return good ? 0 : 1;
}
