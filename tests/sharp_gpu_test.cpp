// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Offscreen comparison. Only the test asks for a read of the presented picture.
#include "../boards/zn/sharp.h"
#include "../frontend/gpu_picture.h"
#include "../frontend/png_write.h"
#include <algorithm>
#include <cstdio>
using namespace mare;

static unsigned xy(unsigned x, unsigned y) {
    return x | (y << 16);
}
static void scene(zn::Gpu &g, int frame) {
    auto send = [&](std::initializer_list<unsigned> words) {
        for (auto w : words) {
            g.Command(w);
        }
    };
    if (frame == 0) {
        g.Control(0x03000000);
        g.Control(0x06000000 | 0x260 | (0xc60 << 12));
        g.Control(0x07000000 | 16 | (256 << 10));
        send({0xe3000000, 0xe407ffff, 0x02002030, 0, xy(256, 240), 0x300000ff, xy(12, 8), 0xff00, xy(190, 20), 0xff0000, xy(42, 130), 0x2000ffff, xy(170, 200),
              xy(225, 24), xy(130, 50), 0x40ff2600, xy(6, 36), xy(240, 220)});
        for (unsigned i = 0; i < 4; i++) {
            send({0xe1000000 | (i << 5), 0x62808020, xy(12 + i * 50, 36), xy(45, 172)});
        }
    } else if (frame == 1) {
        send({0xe6000001, 0x60209fff,
              xy(30, 60), xy(120, 70),
              0xe6000002, 0x60ff0000,
              xy(55, 42), xy(70, 100),
              0xe6000000, 0xa0000000,
              xy(512, 0), xy(4, 1),
              0x11111111, 0x11111111,
              0xa0000000, xy(512, 4),
              xy(2, 1),   0x801f0000,
              0xe1000008, 0x65000000,
              xy(40, 10), ((4 * 64 + 32) << 16),
              xy(16, 1),  0xa0000000,
              xy(512, 4), xy(2, 1),
              0x83e00000, 0x65000000,
              xy(40, 11), ((4 * 64 + 32) << 16),
              xy(16, 1),  0x80000000,
              xy(15, 25), xy(94, 134),
              xy(68, 40)});
    } else if (frame == 2) {
        send({0x80000000, xy(0, 0), xy(0, 256), xy(256, 240)});
        g.Control(0x05000000 | (256 << 10));
    } else if (frame == 3) {
        g.Control(0x08000010);
    } else if (frame == 4) {
        g.Control(0x08000000);
        g.Control(0x05000000);
        g.vram[8 * 1024 + 8] = 0x03ff;
    } else if (frame == 5) {
        g.run = zn::Gpu::NewRun();
        send({0x80000000, xy(76, 35), xy(79, 36), xy(120, 7)});
    } else if (frame == 6) {
        // Draw into the texture page, read it at 16 bpp, then change the
        // same words. Both versions must survive until the GPU has run.
        send({0xe1000108, 0x6000ffff,  xy(512, 0), xy(128, 64), 0x65000000, xy(0, 0),    0,          xy(128, 64), 0x60ff0000,
              xy(512, 0), xy(128, 64), 0x65000000, xy(128, 0),  0,          xy(128, 64), 0xe2000401, 0x65000000,  xy(12, 70),
              0,          xy(110, 50), 0xe2000000, 0x80000000,  xy(512, 0), xy(16, 130), xy(100, 50)});
    } else if (frame == 7) {
        send({0xe1000088,
              0xa0000000,
              xy(512, 64),
              xy(4, 1),
              0x01010101,
              0x01010101,
              0xa0000000,
              xy(512, 128),
              xy(2, 1),
              0xf0000000,
              0x65000000,
              xy(32, 10),
              ((128 * 64 + 32) << 16) | (64 << 8),
              xy(8, 1),
              0xe1000108,
              0x25000000,
              xy(20, 20),
              0x1000,
              xy(86, 20),
              0x01080034,
              xy(20, 106),
              0x3000});
    } else if (frame == 8 || frame == 9 || frame == 10) {
        // A blend drawn twice would be visible if the common prefix of a
        // speculative and a real frame were replayed after restoring it.
        send({0xe1000020, 0x62001111, xy(16, 16), xy(100, 60)});
    } else if (frame == 11) {
        send({0x6000ff00, xy(20, 24), xy(64, 56)});
    }
}

int main() {
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        return 2;
    }
    int bad = 0;
    {
        GpuPicture gpu(256, 240);
        if (!gpu.Init(nullptr) || !gpu.CanDrawSharp()) {
            return 3;
        }
        for (int scale = 2; scale <= 4; scale++) {
            zn::Gpu a, b;
            zn::SharpList list;
            zn::SharpPicture cpu(scale, 1), card(scale, 1, &list);
            std::vector<uint32_t> want, got, unused;
            zn::Gpu checkpoint;
            for (int frame = 0; frame < 13; frame++) {
                const bool ahead = frame == 8 || frame == 10;
                if (ahead) {
                    checkpoint = a;
                    cpu.Leave(a);
                    card.Leave(b);
                } else if (frame == 12) {
                    // Load an earlier board image, with no new draws.
                    a = b = checkpoint;
                    a.run = b.run = zn::Gpu::NewRun();
                }
                cpu.Begin(a, ahead);
                card.Begin(b, ahead);
                scene(a, frame);
                scene(b, frame);
                cpu.End(a);
                card.End(b);
                int w, h;
                cpu.Show(a, want, w, h);
                card.Show(b, unused, w, h);
                if (ahead) {
                    a = b = checkpoint;
                    a.run = b.run = zn::Gpu::NewRun();
                    cpu.Back(a);
                    card.Back(b);
                }
                if (!gpu.DrawSharp(list)) {
                    return 4;
                }
                got.resize(want.size());
                gpu.ReadSharpCheck(got.data());
                if (got.size() != want.size() || a.vram != b.vram) {
                    return 5;
                }
                size_t diff = 0, coloured = 0;
                int peak = 0;
                for (size_t i = 0; i < got.size(); i++) {
                    coloured += !!(want[i] & 0xffffff);
                    if (got[i] != want[i]) {
                        if (!diff) {
                            printf("first %zu,%zu %08x expected %08x ", i % w, i / w, got[i], want[i]);
                        }
                        for (int shift : {0, 8, 16, 24}) {
                            peak = std::max(peak, std::abs(int((want[i] >> shift) & 255) - int((got[i] >> shift) & 255)));
                        }
                        diff++;
                    }
                }
                printf("%dx frame %d: %zu different of %zu, %zu coloured\n", scale, frame, diff, got.size(), coloured);
                if (!coloured || diff) {
                    bad++;
                }
                if (diff) {
                    printf("peak channel difference %d\n", peak);
                }
            }
        }
    }
    SDL_Quit();
    return bad != 0;
}
