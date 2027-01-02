// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
//
// The model viewer's picture (runtime/model.h), made in the display lists before they are drawn: each polygon is the
// stage's, the character's, its shadow's or none of the viewer's (the HUD, the other player), as the game's own rule says
// by its texture, its depth or where it is. The character's are made larger or smaller about the place it stands and
// moved, as polygons, so they are as sharp at any size as the renderer draws; they are put in front of all of the stage,
// or of one plain colour. Both renderers draw the lists as they come out, and know nothing of it.
#pragma once

#include "../machine/pvr.h"

#include <cstdint>
#include <functional>
#include <vector>

namespace naomicomp::video {

enum class ModelPart : uint8_t { Stage, Model, Shadow, Hidden };

// A polygon (one header and one strip, or a sprite) as the rule sees it
struct ModelPoly {
    int list = 0; // (0 opaque, 2 translucent, 4 punch-through)
    uint32_t pcw = 0, isp = 0, tsp = 0, tcw = 0;
    uint32_t word = 0;        // where it is in the parameters
    int index = 0;            // its place among the polygons
    float nearest = 0, furthest = 0; // its depths (1/w): the nearest and the furthest corner's (not "near" and "far": Windows' headers make those nothing)
    float left = 0, top = 0, right = 0, bottom = 0; // on the board's 640 x 480
    uint32_t colour = 0;      // the first corner's (0xAARRGGBB; a sprite's its header's)
    bool Textured() const {
        return pcw & 8;
    }
    // Its texture's place in video memory, its format, and its palette's first entry (formats 5 and 6)
    uint32_t Address() const {
        return (tcw & 0x1FFFFF) << 3;
    }
    unsigned Format() const {
        return (tcw >> 27) & 7;
    }
    unsigned Palette() const {
        return Format() == 5 ? ((tcw >> 21) & 0x3F) << 4 : Format() == 6 ? ((tcw >> 21) & 0x30) << 4 : 0;
    }
};

// Keep the original colors on portraits sharing a 4-bit palette with an edited fighter.
void KeepPortraits(const std::vector<uint32_t> &data, std::vector<uint32_t> &out, const uint32_t *original,
                   uint32_t *palette, bool (*portrait)(const ModelPoly &));

struct ModelView {
    // What each polygon is (its order: as they come in the lists)
    std::function<ModelPart(const ModelPoly &)> part;
    bool plain = false;           // one colour in the stage's place
    uint32_t plainColour = 0;     // (0xAARRGGBB)
    bool shadow = false;          // the character's shadow drawn, where the stage has it
    bool stage = true;            // (false, with no plain colour: the character on the background plane alone)
    float fromX = 320, fromY = 400; // the place in the picture the character is made larger about,
    float toX = 320, toY = 400;     // and where that place goes
    float scale = 1;
};

// The parameters as the viewer has them; how many of the character's polygons touch the picture is put in `seen`
std::vector<uint32_t> ModelScene(const std::vector<uint32_t> &data, const ModelView &view, int &seen);

// (NAOMICOMP_MODEL_POLYS=FILE:RENDER, checks: that render's polygons and what each was taken for, a line each)
void LogModelScene(const std::vector<uint32_t> &data, const ModelView &view, uint64_t render);

// The character alone, at the board's size, of a picture's lists: 0xAABBGGRR, its alpha how much covers what is behind.
// Drawn by the board's rules over black and over white
struct ModelPicture {
    int width = 0, height = 0;
    std::vector<uint32_t> pixels;
};
ModelPicture DrawModel(const Pvr &pvr, const std::vector<uint32_t> &data, const ModelView &view);

// For the color editor's picker: the PVR palette entry (0..1023, or -1 if none/transparent) at each pixel of the 640x480
// picture as currently scaled and panned by `view`
std::vector<int16_t> ModelEntries(const Pvr &pvr, const std::vector<uint32_t> &data, const ModelView &view);

} // namespace naomicomp::video
