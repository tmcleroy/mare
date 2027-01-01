// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
#include "soft_render.h"

#include "../machine/pvr.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iterator>

#include "ta_scene.h"
#include "wide.h"

namespace naomicomp {

using namespace ta;

namespace {
    constexpr uint32_t kToTexture = 0x01000000u; // (FB_W_SOF1's: Render)
}

const SoftRenderer::Wide *SoftRenderer::WideFor(uint32_t frameBuffer, uint64_t renders) const {
    const auto it = m_wide.find(frameBuffer & (Pvr::kVramSize - 1));
    return it != m_wide.end() && renders - it->second.renders < 4 ? &it->second : nullptr;
}

void SoftRenderer::Begin(Pvr &pvr, std::function<void()> after) {
    m_raster.Finish();
    m_scene = m_sceneBefore ? std::make_unique<Scene>(pvr, std::move(*m_sceneBefore)) : std::make_unique<Scene>(pvr);
    Scene &scene = *m_scene;
    const uint32_t tiles = pvr.regs[kGlobTileClip >> 2];
    const int columns = std::min(static_cast<int>((tiles & 0x3F) + 1), 40), rows = std::min(static_cast<int>(((tiles >> 16) & 0xF) + 1), 32);
    // (a picture for a texture is written only inside the pixel clip: the tiles past it are not drawn. Virtua Fighter 4's
    // mirroring floor keeps 512 x 256 of a 640 x 480 one. Not when the scaler puts other lines there)
    int drawnColumns = columns, drawnRows = rows;
    if ((pvr.regs[kFbWSof1 >> 2] & kToTexture) && !allTiles && (pvr.regs[kScalerCtl >> 2] & 0x1FFFF) == 0x400) {
        drawnColumns = std::min(columns, static_cast<int>((pvr.regs[kFbXClip >> 2] >> 16) & 0x7FF) / 32 + 1);
        drawnRows = std::min(rows, static_cast<int>((pvr.regs[kFbYClip >> 2] >> 16) & 0x3FF) / 32 + 1);
        // (nor are polygons wholly outside them kept: most of that mirror's scene. A view moved or narrowed after this has them all)
        if (((pvr.wide.side <= 0 && pvr.wide.squeeze == 1.0f) || pvr.wide.pillarbox) && !m_raster.keepParts) {
            scene.right = drawnColumns * 32, scene.bottom = drawnRows * 32;
        }
    }
    scene.Parse(pvr.renderData);
    withVolumes += !scene.volumes[0].empty() || !scene.volumes[1].empty();
    // The wide picture (Pvr::wide): `side` more columns each side, the board's own in the middle as they always are
    // (pillarboxed: drawn as the board's, black at the sides)
    // A picture for a texture (FB_W_SOF1's bit 24) has only the board's: nobody sees more
    m_side = pvr.wide.pillarbox || (pvr.regs[kFbWSof1 >> 2] & kToTexture) ? 0 : std::max(0, pvr.wide.side);
    scene.Widen(pvr.wide, false);
    m_regs = pvr.regs;
    m_view = pvr.wide;
    m_raster.wholeColumns = columns, m_raster.wholeRows = rows;
    m_raster.Start(scene, drawnColumns, drawnRows, m_side, std::move(after));
}

void SoftRenderer::Made() {
    m_raster.Scale(m_regs[kScalerCtl >> 2], m_regs[kYCoeff >> 2]);
    m_width = m_raster.width - 2 * m_side;
    m_height = m_raster.height;
    const uint32_t xclip = m_regs[kFbXClip >> 2], yclip = m_regs[kFbYClip >> 2];
    m_clipX0 = static_cast<int>(xclip & 0x7FF), m_clipX1 = std::min(static_cast<int>((xclip >> 16) & 0x7FF) + 1, m_width);
    m_clipY0 = static_cast<int>(yclip & 0x3FF), m_clipY1 = std::min(static_cast<int>((yclip >> 16) & 0x3FF) + 1, m_height);
}

void SoftRenderer::Finish(Pvr &pvr) {
    if (!m_scene) {
        return;
    }
    m_raster.Finish();
    m_sceneBefore = std::move(m_scene); // (for the room its lists have)
}

void SoftRenderer::Raster(Pvr &pvr) {
    Begin(pvr, [this] { Made(); });
    Finish(pvr);
}

namespace {
    // A row of the picture as the display's read-out gives it, 0xAABBGGRR
    void ReadOut(const BoardRaster &raster, uint32_t ctrl, int side, int y, int from, int to, uint32_t *out) {
        for (int x = from; x < to; x++) {
            const uint32_t c = BoardRaster::Stored(raster.colour[static_cast<size_t>(y) * raster.width + x], x - side, y, ctrl, true);
            out[x] = 0xFF000000u | (c & 0xFF) << 16 | (c & 0xFF00) | (c >> 16 & 0xFF);
        }
    }
} // namespace

bool SoftRenderer::SizeAhead(int &width, int &height, int &side) const {
    const uint32_t scaler = m_regs[kScalerCtl >> 2], tiles = m_regs[kGlobTileClip >> 2];
    if ((scaler & 0xFFFF) != 0x400 || (scaler & (1u << 16))) {
        return false;
    }
    width = std::min(static_cast<int>((tiles & 0x3F) + 1), 40) * 32 + 2 * m_side;
    height = std::min(static_cast<int>(((tiles >> 16) & 0xF) + 1), 32) * 32;
    side = m_side;
    return true;
}

void SoftRenderer::Start(Pvr &pvr, Picture &out) {
    Begin(pvr, [this, &out] {
        Made();
        // (the scaler's filter writes one line less than it reads: the picture stays the height the display shows)
        const uint32_t tiles = m_regs[kGlobTileClip >> 2];
        out.width = m_raster.width;
        out.side = m_side;
        out.height = std::max(m_height, std::min(static_cast<int>(((tiles >> 16) & 0xF) + 1), 32) * 32);
        if ((m_regs[kScalerCtl >> 2] & 0xFFFF) > 0x480) {
            out.height = m_height; // (made to fewer lines than it is drawn at)
        }
        out.pixels.assign(static_cast<size_t>(out.width) * out.height, 0xFF000000u);
        const uint32_t ctrl = m_regs[kFbWCtrl >> 2];
        const bool all = m_clipX0 == 0 && m_clipX1 == m_width;
        const int shownFrom = all ? 0 : m_side + m_clipX0;
        const int shownTo = all ? m_raster.width : m_side + m_clipX1;
        for (int y = m_clipY0; y < m_clipY1; y++) {
            ReadOut(m_raster, ctrl, m_side, y, shownFrom, shownTo, &out.pixels[static_cast<size_t>(y) * out.width]);
        }
    });
}

namespace {
    // A line's pixels as FB_W_CTRL's 16-bit formats put them in memory: BoardRaster::Packed's, a line at a time
    void PackLine(const uint32_t *in, int count, int x, int y, uint32_t ctrl, uint8_t *out) {
        static const uint8_t kDither[4][4] = {{5, 13, 7, 15}, {9, 1, 11, 3}, {6, 14, 4, 12}, {10, 2, 8, 0}};
        uint32_t add[4] = {};
        for (int i = 0; i < 4 && (ctrl & 8); i++) {
            add[i] = kDither[y & 3][(x + i) & 3];
        }
        const unsigned format = ctrl & 3, redBits = format == 2 ? 4 : 5, greenBits = format == 1 ? 6 : redBits;
        const uint32_t redMost = (1u << redBits) - 1, greenMost = (1u << greenBits) - 1;
        const unsigned redDown = 8 - redBits, greenDown = 8 - greenBits, greenUp = redBits, redUp = redBits + greenBits;
        const uint32_t top = (ctrl >> 8) & 0x8000, threshold = (ctrl >> 16) & 0xFF;
        for (int i = 0; i < count; i++) {
            const uint32_t c = in[i], d = add[i & 3], dr = d >> (redBits - 4), dg = d >> (greenBits - 4);
            const uint32_t r = std::min((((c >> 16) & 0xFF) + dr) >> redDown, redMost);
            const uint32_t g = std::min((((c >> 8) & 0xFF) + dg) >> greenDown, greenMost);
            const uint32_t b = std::min(((c & 0xFF) + dr) >> redDown, redMost);
            uint32_t v = r << redUp | g << greenUp | b;
            if (format == 0) {
                v |= top;
            } else if (format == 2) {
                v |= std::min(((c >> 24) + dr) >> redDown, redMost) << 12;
            } else if (format == 3) {
                v |= (c >> 24) >= threshold ? 0x8000u : 0u;
            }
            out[2 * i] = static_cast<uint8_t>(v);
            out[2 * i + 1] = static_cast<uint8_t>(v >> 8);
        }
    }
} // namespace

void SoftRenderer::Render(Pvr &pvr, Pvr *mirror) {
    Raster(pvr);
    const uint32_t ctrl = pvr.regs[kFbWCtrl >> 2];
    const uint32_t base = pvr.regs[kFbWSof1 >> 2];
    // FB_W_SOF1's bit 24 (past the 16 MB) sends the picture into a texture instead, laid out as the 64-bit path reads
    // textures, not through the 32-bit path a frame buffer goes through (Flycast's render to texture). Virtua Tennis 2
    // draws its replays into one and shows it on a quad: put through the 32-bit path, the texture read back was two
    // pictures a column apart
    const bool toTexture = base & kToTexture;
    if (pvr.wide.side > 0 && !toTexture) {
        // (the wide picture kept beside the frame buffer, for the one it was drawn for)
        const int pad = m_side ? 0 : pvr.wide.side;
        Wide &w = m_wide[pvr.regs[kFbWSof1 >> 2] & (Pvr::kVramSize - 1)];
        w.width = m_raster.width + 2 * pad;
        w.height = std::max(m_height, 480);
        w.side = m_side + pad;
        w.pillarbox = m_side == 0;
        w.renders = pvr.renders;
        w.pixels.assign(static_cast<size_t>(w.width) * w.height, 0xFF000000u);
        for (int y = 0; y < m_height; y++) {
            ReadOut(m_raster, ctrl, m_side, y, 0, m_raster.width, &w.pixels[static_cast<size_t>(y) * w.width + pad]);
        }
    }

    // Into video memory, in the format FB_W_CTRL asks for: a line made in its bytes, then put there
    const uint32_t stride = (pvr.regs[kFbWLineStride >> 2] & 0x1FF) * 8;
    const unsigned pack = ctrl & 7, size = pack < 4 ? 2 : pack == 4 ? 3 : 4;
    const int count = m_clipX1 - m_clipX0;
    if (count <= 0) {
        return;
    }
    std::vector<uint8_t> line(static_cast<size_t>(count) * size);
    for (int y = m_clipY0; y < m_clipY1; y++) {
        const uint32_t *in = &m_raster.colour[static_cast<size_t>(y) * m_raster.width + m_clipX0 + m_side];
        if (pack < 4) {
            PackLine(in, count, m_clipX0, y, ctrl, line.data());
        } else {
            for (int i = 0; i < count; i++) {
                uint8_t *o = &line[static_cast<size_t>(i) * size];
                o[0] = static_cast<uint8_t>(in[i]), o[1] = static_cast<uint8_t>(in[i] >> 8), o[2] = static_cast<uint8_t>(in[i] >> 16);
                if (size == 4) {
                    o[3] = static_cast<uint8_t>(pack == 6 ? in[i] >> 24 : 0);
                }
            }
        }
        const uint32_t start = base + static_cast<uint32_t>(y) * stride + static_cast<uint32_t>(m_clipX0) * size;
        for (Pvr *to : {&pvr, mirror}) {
            if (to) {
                Put(*to, start, line, toTexture);
            }
        }
    }
}

void SoftRenderer::Put(Pvr &pvr, uint32_t start, const std::vector<uint8_t> &line, bool toTexture) {
    const uint32_t length = static_cast<uint32_t>(line.size());
    if (const uint32_t at = start & (Pvr::kVramSize - 1); toTexture && at + length <= Pvr::kVramSize) {
        std::memcpy(&pvr.vram[at], line.data(), length);
        pvr.Touch(at, length);
        return;
    }
    // (a word at a time: the 32-bit path has the two banks' words side by side)
    uint32_t touched = 0xFFFFFFFF; // (the page last marked as written)
    for (uint32_t i = 0; i < length;) {
        const uint32_t o = (start + i) & (Pvr::kVramSize - 1), part = std::min(4 - (o & 3), length - i);
        const uint32_t at = toTexture ? o : Pvr::Map32(o) + (o & 3);
        std::memcpy(&pvr.vram[at], &line[i], part);
        if (at >> 12 != touched) {
            touched = at >> 12;
            pvr.Touch(at, part);
        }
        i += part;
    }
}

} // namespace naomicomp
