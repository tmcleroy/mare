// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// For backdrop.py: Virtua Fighter 2's show taken apart. For each frame from A to B, 496 x 384 bytes of brightness three times: the polygons
// (0: none), the maps behind them, the maps before them (0: none). Not a part of any build: compiled by hand with vf2's objects and
// libraries, from the root of the tree
//   layers A B OUT.raw OUT.txt [once]      (once: as with Draw at once, not as the board shows it)
#include <algorithm>
#include <cstdio>
#include <functional>
#include <memory>
#include <vector>
#include <string>
#include <cstring>
#include <cstdint>
#include <utility>
#define private public
#include "boards/model2/cabinet.h"
#undef private
using namespace mare;using namespace mare::model2;
int main(int n, char **v) {
    GameConfig g;
    std::string e;
    ReadGameConfig("games/vf2/game.cfg", g, e);
    Cabinet c;
    if (!c.Load("../model2-roms", g, e)) {
        puts(e.c_str());
        return 1;
    }
    const int a = atoi(v[1]), b = atoi(v[2]), N = 496 * 384, back = n > 5 ? 0 : Video::kHeld;
    FILE *o = fopen(v[3], "wb"), *t = fopen(v[4], "w");
    const auto bright = [](uint32_t p) { return static_cast<uint8_t>(std::max(1u, ((p & 255) * 77 + (p >> 8 & 255) * 150 + (p >> 16 & 255) * 29) >> 8)); };
    for (int f = 0; f < b; f++) {
        c.RunFrame();
        c.soundOut.clear();
        if (f < a) {
            continue;
        }
        Video &V = c.m->video;
        const auto take = [&] {
            std::vector<uint32_t> whole(N);
            V.Draw(whole.data(), back);
            std::vector<uint32_t> behind(N, V.m_pens[0]), before(N, 0x01000000);
            V.DrawTiles(behind.data(), 3, false, true), V.DrawTiles(behind.data(), 2, false, true), V.DrawTiles(behind.data(), 1, false, false), V.DrawTiles(behind.data(), 0, false, false);
            for (int l = 3; l >= 0; l--) {
                V.DrawTiles(before.data(), l, true, false);
            }
            std::vector<uint8_t> p(3 * N);
            for (int i = 0; i < N; i++) {
                p[i] = V.m_solid[i] ? bright(V.m_solid[i]) : 0;
                p[N + i] = bright(behind[i]);
                p[2 * N + i] = before[i] != 0x01000000 ? bright(before[i]) : 0;
            }
            fwrite(p.data(), 1, p.size(), o);
            fprintf(t, "%d %u", f, c.m->lists);
            for (int i = 0; i < 8; i++) {
                fprintf(t, " %04x", V.tiles[0x5000 + i]);
            }
            fprintf(t, "  %04x %04x\n", c.Read(0x503010, 2), c.Read(0x503012, 2));
        };
        V.DrawSolid(back);
        back ? c.m->LookAhead(take) : take();
    }
    fclose(o);
    fclose(t);
}
