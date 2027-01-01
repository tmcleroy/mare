// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The PowerVR2's drawing, done on the CPU: the display lists the tile accelerator took (Pvr::renderData) drawn by the
// board's own rules (board_raster.h) into the frame buffer the game asked for (FB_W_SOF1, in its pixel format).
// The window's picture at the board's resolution, the reference for the GPU renderer's, and what headless checks look at.
//
// Facts from the PowerVR2 documentation as MAME's powervr2.cpp describes it (BSD-3-Clause, Olivier Galibert;
// THIRD_PARTY_NOTICES.md).
#pragma once

#include "board_raster.h"
#include "../machine/pvr.h"
#include "ta_scene.h"

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <vector>

namespace naomicomp {

class Pvr;

class SoftRenderer {
public:
    SoftRenderer() = default;
    ~SoftRenderer() {
        m_raster.Finish(); // (its threads draw into what the others here are)
    }
    // Draws the lists into video memory's frame buffer (and the same frame buffer into `mirror`'s video memory)
    void Render(Pvr &pvr, Pvr *mirror = nullptr);
    // How many polygons the last render drew (for checks)
    size_t Polygons() const {
        return m_raster.Polygons();
    }
    // (checks: renders that sent modifier volumes, the chip's shadow shapes, which are not drawn)
    uint64_t withVolumes = 0;
    // (checks: a picture for a texture with every tile and polygon drawn, those that aren't kept too)
    bool allTiles = false;
    // The render's picture alone, as the frame buffer's format keeps it: 0xAABBGGRR, `side` columns more each side
    // (widescreen; past where the stage is shown, black). Nothing in video memory changes
    struct Picture {
        int width = 0, height = 0, side = 0;
        std::vector<uint32_t> pixels;
    };
    void Draw(Pvr &pvr, Picture &out) {
        Start(pvr, out);
        Finish(pvr);
    }
    // The same in two halves: all that is read of the board is read by Start, and the picture is made by the raster's
    // threads while the board goes on. `out` is whole after Finish, which waits for it (nothing to finish: does nothing)
    void Start(Pvr &pvr, Picture &out);
    void Finish(Pvr &pvr);
    // The size the picture of the last Start will have, before it is made. False: known only then (the scaler's doing)
    bool SizeAhead(int &width, int &height, int &side) const;
    // The wide picture of a render drawn wide (Pvr::wide), by the frame buffer it was drawn for: 0xAABBGGRR as the
    // display's read-out, `side` columns more each side than the board's. The one for a frame buffer if one of the
    // last few renders drew it wide; else null
    struct Wide {
        int width = 0, height = 0, side = 0;
        bool pillarbox = false; // (black at the sides)
        uint64_t renders = 0;
        std::vector<uint32_t> pixels;
    };
    const Wide *WideFor(uint32_t frameBuffer, uint64_t renders) const;

private:
    // The scene into m_raster: what it needs of the board, then (Made, once the tiles are done) through the scaler
    void Begin(Pvr &pvr, std::function<void()> after);
    void Made();
    void Raster(Pvr &pvr);
    // A line's bytes into video memory from FB_W_SOF1's offset `start` on
    static void Put(Pvr &pvr, uint32_t start, const std::vector<uint8_t> &line, bool toTexture);
    std::unique_ptr<ta::Scene> m_scene; // (the one being drawn)
    std::unique_ptr<ta::Scene> m_sceneBefore;
    std::array<uint32_t, 0x2000 / 4> m_regs{};
    Pvr::WideView m_view;
    BoardRaster m_raster;
    int m_width = 640, m_height = 480, m_side = 0; // (the board's picture, and the columns added each side)
    int m_clipX0 = 0, m_clipX1 = 0, m_clipY0 = 0, m_clipY1 = 0;
    std::map<uint32_t, Wide> m_wide;
};

} // namespace naomicomp
