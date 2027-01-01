// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// How long the PowerVR2 takes to draw a scene (docs/TIMING.md): from STARTRENDER to its end-of-render interrupts.
// The chip draws the screen a 32 x 32 tile at a time, in three stages that run beside each other: the ISP finds what is
// seen (every triangle listed in the tile), the TSP textures and shades it, and the finished tile is written out to the
// frame buffer. A tile takes about as long as the slowest of the three.
//
// What each piece of work costs was measured on a Dreamcast by skmp's dreamcast-tests (pvr-tests/timemeas) and is
// written up in polly2-rtl's docs/timing.md; the numbers are from there, the code is this project's. Times are in the
// chip's clocks (100 MHz). The result decides when the game's interrupts come, so it is the same on every machine:
// whole-number arithmetic wherever the scene's own floats are not.
#pragma once

#include "beside.h"

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace naomicomp {

class RenderTime {
public:
    // A triangle, or a sprite (a four-cornered one, which the chip takes as one piece)
    struct Prim {
        float x[4], y[4], z[4];
        uint32_t isp = 0;          // (its ISP word: the depth compare, the culling)
        uint8_t corners = 3;       // 3, or 4 for a sprite
        bool turned = false;       // (every other triangle of a strip is wound the other way)
        bool follows = false;      // (not the first triangle of its strip)
        uint16_t setup = 39;       // the TSP's work to set it up, once in each tile it is seen in
        uint16_t runStart = 4 * 16; // ...to start each run of its pixels on a line (in sixteenths)
        uint16_t pixel = 16;       // ...and for each pixel (in sixteenths)
    };
    enum List { kOpaque, kOpaqueVolume, kTranslucent, kTranslucentVolume, kPunchThrough, kLists };
    struct Tile {
        int x = 0, y = 0;           // (in tiles)
        bool keepDepth = false, presorted = false, noWriteOut = false;
        uint8_t open = 0x1F;        // (the lists it has, a bit each)
        std::vector<uint32_t> lists[kLists]; // (indices into `prims`; a modifier volume's triangles are only counted)
    };
    struct Result {
        uint64_t isp = 0, tsp = 0, video = 0; // clocks from STARTRENDER to each interrupt
    };

    // A tile's fixed work (the depth buffer cleared and the background's set-up); STARTRENDER to the first tile's work
    // and the last tile's handover; the least the ISP spends on a primitive listed in a tile
    static constexpr unsigned kTileFixed = 142, kRenderFixed = 400, kLeast = 15;

    std::vector<Prim> prims;
    float backgroundDepth = 0;
    unsigned writeOut = 1045; // (a tile's, by the frame buffer's format: WriteOutClocks)
    unsigned displayStall = 0; // (clocks the display takes of each scan line's: the core waits)
    unsigned lineClocks = 3178;

    static unsigned WriteOutClocks(uint32_t fbWCtrl);
    // The costs of a polygon's kind: its ISP, TSP and texture control words, whether its offset colour is seen (not all
    // 0), and how many texels it steps by a pixel (in sixteenths)
    static void Costs(Prim &p, uint32_t tsp, uint32_t tcw, uint32_t palRamCtrl, bool offsetSeen, unsigned step, List list);

    // A scene as the tile accelerator was given it (Pvr::renderData), in the tiles the region array in video memory lists:
    // its time with the registers as they are at STARTRENDER
    Result Scene(const std::vector<uint32_t> &data, const std::array<uint32_t, 0x2000 / 4> &regs, const std::vector<uint8_t> &vram);
    // Scene in two: Begin reads the registers and the region array (on the caller's thread, at STARTRENDER), Run the
    // parameters
    void Begin(const std::array<uint32_t, 0x2000 / 4> &regs, const std::vector<uint8_t> &vram);
    Result Run(const std::vector<uint32_t> &data);

    // Run on a thread of its own after Begin, with the given rounding (the SH4's: the sums are of floats): `data` is
    // left alone until Collect. As it reads the parameters it finds how soon the first of the three interrupts can be at
    // the earliest; Known waits until that is at least `clocks` from STARTRENDER (false) or the time is known (true).
    // Collect waits for the time
    void Launch(const std::vector<uint32_t> &data, int rounding);
    bool Known(uint64_t clocks);
    Result Collect();
    bool Launched() const {
        return m_launched;
    }

    void Start();              // (a new scene's tiles, with the fields above set)
    void Add(const Tile &tile);
    Result Finish() const;

    // What the tiles came to (for the calibration tool)
    uint64_t sumIsp = 0, sumTsp = 0, sumWrite = 0, tiles = 0;

    RenderTime() = default;
    RenderTime(const RenderTime &) = delete;
    RenderTime &operator=(const RenderTime &) = delete;
    ~RenderTime();

    // Threads besides the caller's that Scene shares a scene's tiles with (0: all on the caller's). The time is the same
    // whatever their number
    unsigned threads = 0;

private:
    // Of each tile's 32 lines, one in kLineStep is looked at and stands for those beside it
    static constexpr int kLineStep = 4, kLines = 32 / kLineStep;
    // What a tile is worked out in: its depths and what is seen at each place, and its primitives' runs. A tile that is
    // drawn onto what was there starts from the depths the one before left
    struct Work {
        std::array<float, 32 * kLines> depth{};
        std::array<uint32_t, 32 * kLines> tag{};
        std::array<uint8_t, 32 * kLines> layers{};
        std::vector<uint32_t> cost; // (by primitive: this tile's runs and pixels)
        std::vector<uint32_t> seen;
        unsigned runs = 0;
        void Count(const RenderTime &rt, uint32_t prim, unsigned run);
        unsigned Shade(const RenderTime &rt);
    };
    // A tile's three stages' work, before they are put one after another
    struct Cost {
        unsigned isp = 0, tsp = 0, write = 0, runs = 0;
    };
    template <class F> void Rows(const Prim &p, int x0, int y0, F &&row) const;
    Cost Measure(const Tile &tile, Work &w) const;
    void Place(const Cost &c);
    Work m_work;
    std::vector<Tile> m_tiles;
    std::array<std::vector<uint16_t>, 64 * 64> m_at; // (the tiles at each place on the screen)
    std::array<int16_t, 64 * 64> m_only{}; // (the one tile at a place, or -1: none or more than one)
    struct Queued {
        unsigned runs;
        uint64_t tspEnd;
    };
    std::vector<Queued> m_queue; // (the last tiles: what the ISP may be ahead by)
    uint64_t m_ispEnd = 0, m_tspEnd = 0, m_writeEnd = 0;
    unsigned m_lastWrite = 0;

    // (the tiles shared out: each thread a run of them, cut where a tile starts from cleared depths)
    void Shared(size_t count);
    // Work in `parts` pieces, piece 0 on the caller's thread and the others on the threads besides it (all on the
    // caller's with none), each with the caller's rounding
    void Together(unsigned parts, const std::function<void(unsigned)> &piece);
    // What the scene's parameters gave, in their order: each primitive's costs to work out, and each primitive or
    // modifier volume triangle to be listed in the tiles it is in (its place in tiles; tx0 -1: in none)
    struct Pending {
        uint32_t tsp = 0, tcw = 0;
        float u[3] = {}, v[3] = {};
        bool texture = false, seen = false;
        uint8_t which = 0;
    };
    struct Item {
        int16_t tx0 = -1, tx1 = 0, ty0 = 0, ty1 = 0;
        uint32_t index = 0; // (a primitive's; 0 for a volume's, only counted)
        uint8_t which = 0;
        bool prim = false;
    };
    std::vector<Pending> m_pending;
    // What Begin found for the soonest time: each place's tiles' lists (sums over the screen, a list's places from the
    // corner to each one), and the clocks every tile takes whatever is in it
    std::array<std::array<uint16_t, 65 * 65>, kLists> m_openSum{};
    uint64_t m_tilesFixed = 0;
    void Soonest(uint64_t clocks);
    uint64_t Stalled(uint64_t clocks) const {
        return displayStall ? clocks * lineClocks / (lineClocks - displayStall) : clocks;
    }
    uint32_t m_palRamCtrl = 0;
    size_t m_count = 0;
    Beside m_beside;
    bool m_launched = false;
    Result m_result;
    std::atomic<uint64_t> m_soonest{0};
    std::atomic<bool> m_finished{false}, m_waiting{false};
    std::mutex m_soonMutex;
    std::condition_variable m_soonChanged;
    std::vector<Item> m_items;
    void Arrange(size_t count, uint32_t palRamCtrl);
    static void Box(Item &item, const float *x, const float *y, unsigned corners);
    std::vector<Cost> m_costs;
    std::vector<std::unique_ptr<Work>> m_works;
    std::vector<std::thread> m_crew;
    std::mutex m_mutex;
    std::condition_variable m_given, m_done;
    std::function<void(unsigned)> m_job;
    uint64_t m_jobNumber = 0;
    unsigned m_busy = 0;
    bool m_over = false;
};

} // namespace naomicomp
