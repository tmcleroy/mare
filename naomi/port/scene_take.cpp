// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The scene export's picture taken apart (scene_take.h)
#include "scene_take.h"

#include "../video/board_raster.h"
#include "../video/ta_scene.h"

#include <algorithm>
#include <cstring>

namespace naomicomp {

using namespace ta;

std::shared_ptr<RenderSnapshot> RenderKeeper::Keep(const Pvr &pvr) {
    constexpr size_t kPage = RenderSnapshot::kPage;
    const size_t pages = pvr.vram.size() / kPage;
    auto kept = std::make_shared<RenderSnapshot>();
    const bool same = m_of == &pvr && m_pages.size() == pages;
    if (!same) {
        m_of = &pvr;
        m_pages.assign(pages, nullptr);
        m_gen.assign(pages, 0);
    }
    for (size_t p = 0; p < pages; p++) {
        if (m_pages[p] && m_gen[p] == pvr.pageGen[p]) {
            continue;
        }
        auto page = std::make_shared<RenderSnapshot::Page>();
        std::memcpy(page->data(), pvr.vram.data() + p * kPage, kPage);
        m_pages[p] = std::move(page);
        m_gen[p] = pvr.pageGen[p];
        kept->bytes += kPage;
    }
    kept->pages = m_pages;
    kept->regs = pvr.regs;
    kept->renderData = pvr.renderData;
    kept->renders = pvr.renders;
    kept->wide = pvr.wide;
    kept->buffer = pvr.regs[kFbWSof1 >> 2] & (Pvr::kVramSize - 1);
    kept->bytes += kept->renderData.size() * 4 + pages * sizeof(kept->pages[0]);
    return kept;
}

void RenderKeeper::Clear() {
    m_of = nullptr;
    m_pages.clear();
    m_gen.clear();
}

std::unique_ptr<Pvr> RenderSnapshot::Board() const {
    auto pvr = std::make_unique<Pvr>();
    for (size_t p = 0; p < pages.size(); p++) {
        std::memcpy(pvr->vram.data() + p * kPage, pages[p]->data(), kPage);
    }
    pvr->regs = regs;
    pvr->renderData = renderData;
    pvr->renders = renders;
    pvr->wide = wide;
    return pvr;
}

int WideSide(const Pvr &pvr) {
    return pvr.wide.pillarbox ? 0 : std::max(0, pvr.wide.side);
}

namespace {
    // Each triangle of a list: whether its polygon is flat on the screen, every corner at one depth (a sprite's two
    // triangles are one polygon)
    std::vector<uint8_t> Flat(const std::vector<Triangle> &tris) {
        std::vector<uint8_t> flat(tris.size());
        for (size_t i = 0; i < tris.size();) {
            size_t end = i + 1;
            while (end < tris.size() && tris[end].word == tris[i].word) {
                end++;
            }
            bool isFlat = true;
            for (size_t k = i; k < end && isFlat; k++) {
                for (const Vertex &v : tris[k].v) {
                    isFlat = isFlat && v.z == tris[i].v[0].z;
                }
            }
            std::fill(flat.begin() + static_cast<std::ptrdiff_t>(i), flat.begin() + static_cast<std::ptrdiff_t>(end), isFlat);
            i = end;
        }
        return flat;
    }
    // ABGR (as the pictures are kept) from the raster's ARGB
    uint32_t Abgr(uint32_t argb, uint32_t alpha) {
        return (alpha << 24) | (argb & 0xFF) << 16 | (argb & 0xFF00) | (argb >> 16 & 0xFF);
    }
} // namespace

bool TakeScene(Pvr &pvr, port::Scene &out, const std::function<void()> &pause) {
    if (pvr.renderData.empty()) {
        return false;
    }
    Scene parsed(pvr);
    parsed.Parse(pvr.renderData);
    const auto &regs = pvr.regs;
    const uint32_t tiles = regs[kGlobTileClip >> 2];
    const int columns = std::min(static_cast<int>((tiles & 0x3F) + 1), 40), rows = std::min(static_cast<int>(((tiles >> 16) & 0xF) + 1), 32);
    const int side = WideSide(pvr);
    parsed.Widen(pvr.wide, false);

    // Each drawing as soft_render.cpp makes the picture: the tiles, then the scaler
    BoardRaster raster;
    raster.threads = 0; // (each writer draws by itself: several frames at once, not one frame on several threads)
    raster.keepParts = true;
    raster.pause = pause;
    const std::vector<uint8_t> flats[] = {Flat(parsed.lists[0]), Flat(parsed.lists[4]), Flat(parsed.lists[2])}; // (kLists' order)
    raster.opaqueOut = &flats[0];
    raster.Start(parsed, columns, rows, side);
    raster.Finish();
    raster.Scale(regs[kScalerCtl >> 2], regs[kYCoeff >> 2]);
    // A part of it: one list's flat polygons or its deep ones, over the background or over black and white
    auto draw = [&](int list, const std::vector<uint8_t> &flat, bool isFlat, bool plain) {
        raster.DrawPart(parsed, list, [&](size_t triangle) { return (flat[triangle] != 0) == isFlat; }, plain, 0xFF000000u, 0xFFFFFFFFu);
        raster.Scale(regs[kScalerCtl >> 2], regs[kYCoeff >> 2]);
    };
    // (the picture's size and the part of it the clip registers let be drawn: as SoftRenderer::Start has them)
    const int width = raster.width, boardWidth = raster.width - 2 * side, drawnHeight = raster.height;
    const int height = (regs[kScalerCtl >> 2] & 0xFFFF) > 0x480 ? drawnHeight : std::max(drawnHeight, rows * 32);
    const uint32_t xclip = regs[kFbXClip >> 2], yclip = regs[kFbYClip >> 2];
    const int clipX0 = static_cast<int>(xclip & 0x7FF), clipX1 = std::min(static_cast<int>((xclip >> 16) & 0x7FF) + 1, boardWidth);
    const int clipY0 = static_cast<int>(yclip & 0x3FF), clipY1 = std::min(static_cast<int>((yclip >> 16) & 0x3FF) + 1, drawnHeight);
    const bool all = clipX0 == 0 && clipX1 == boardWidth;
    const int fromX = all ? 0 : side + clipX0, toX = all ? width : side + clipX1;
    const uint32_t ctrl = regs[kFbWCtrl >> 2];
    const size_t size = static_cast<size_t>(width) * height;

    out.width = width;
    out.height = height;
    out.pixelAspect = 1;
    out.picture.assign(size, 0xFF000000u);
    for (int y = clipY0; y < clipY1; y++) {
        for (int x = fromX; x < toX; x++) {
            out.picture[static_cast<size_t>(y) * width + x] =
                Abgr(BoardRaster::Stored(raster.colour[static_cast<size_t>(y) * raster.width + x], x - side, y, ctrl, true), 0xFF);
        }
    }
    out.note = "Each display list drawn alone by the board's rules at its resolution, over a black background and a white one; "
               "how see-through a pixel is comes from the two. 2d: polygons with every corner at one depth (sprites, text, "
               "panels); 3d: the rest. A part has what its list draws, also where another list covers it.";

    // The background plane by itself: one colour (the backdrop), or a layer
    {
        draw(-1, flats[0], false, false);
        std::vector<uint32_t> pixels(size, 0);
        bool one = true;
        const uint32_t first = raster.colour.empty() ? 0 : raster.colour[static_cast<size_t>(clipY0) * raster.width + fromX];
        for (int y = clipY0; y < clipY1; y++) {
            for (int x = fromX; x < toX; x++) {
                const uint32_t c = raster.colour[static_cast<size_t>(y) * raster.width + x];
                one = one && (c & 0xFFFFFF) == (first & 0xFFFFFF);
                pixels[static_cast<size_t>(y) * width + x] = Abgr(c, 0xFF);
            }
        }
        out.backdrop = Abgr(first, 0) & 0xFFFFFF;
        if (!one) {
            port::SceneLayer layer;
            layer.name = "background";
            layer.kind = "background";
            layer.pixels = std::move(pixels);
            layer.empty = false;
            out.layers.push_back(std::move(layer));
        }
    }

    // Each list's flat and deep polygons alone, over black and over white
    static const struct {
        int list;
        const char *name;
    } kLists[] = {{0, "opaque"}, {4, "punch-through"}, {2, "translucent"}};
    for (size_t n = 0; n < std::size(kLists); n++) {
        const auto &list = kLists[n];
        for (const int flat : {0, 1}) {
            const std::ptrdiff_t triangles = std::count(flats[n].begin(), flats[n].end(), static_cast<uint8_t>(flat));
            if (!triangles) {
                continue;
            }
            port::SceneLayer layer;
            layer.name = std::string(list.name) + (flat ? "-2d" : "-3d");
            layer.kind = "polygons";
            layer.extra = std::string("\"list\": \"") + list.name + "\", \"polygons\": \"" + (flat ? "2d" : "3d") +
                          "\", \"triangles\": " + std::to_string(triangles);
            if (n == 0 && !flat) {
                raster.DrawKept(parsed); // (most of it was drawn on the way to the picture)
                raster.Scale(regs[kScalerCtl >> 2], regs[kYCoeff >> 2]);
            } else {
                draw(list.list, flats[n], flat == 1, true);
            }
            if (pause) {
                pause();
            }
            layer.pixels.assign(size, 0);
            for (int y = clipY0; y < clipY1; y++) {
                for (int x = fromX; x < toX; x++) {
                    const size_t at = static_cast<size_t>(y) * raster.width + x;
                    const uint32_t b = raster.colour[at], w = raster.other[at];
                    if (((b ^ w) & 0xFFFFFF) == 0) {
                        layer.pixels[static_cast<size_t>(y) * width + x] = Abgr(b, 0xFF); // (covered)
                        layer.empty = false;
                        continue;
                    }
                    int through = 0; // (how much of the background shows: the white less the black, of 255 a channel)
                    for (int s = 0; s < 24; s += 8) {
                        through += std::max(0, static_cast<int>((w >> s) & 0xFF) - static_cast<int>((b >> s) & 0xFF));
                    }
                    const int alpha = 255 - (through + 1) / 3;
                    if (alpha <= 2) {
                        continue;
                    }
                    uint32_t colour = 0;
                    for (int s = 0; s < 24; s += 8) {
                        colour |= static_cast<uint32_t>(std::min(255, static_cast<int>((b >> s) & 0xFF) * 255 / alpha)) << s;
                    }
                    layer.pixels[static_cast<size_t>(y) * width + x] = Abgr(colour, static_cast<uint32_t>(alpha));
                    layer.empty = false;
                }
            }
            out.layers.push_back(std::move(layer));
        }
    }
    return true;
}

} // namespace naomicomp
