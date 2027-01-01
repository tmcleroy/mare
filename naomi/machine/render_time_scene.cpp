// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// A scene's display lists, as the tile accelerator took them, into the triangles and tiles the render time is worked
// out from (render_time.h). The parameters' layout is video/ta_scene.h's; only what costs time is read here.
#include "render_time.h"

#include "pvr.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cfenv>
#include <cstring>

namespace naomicomp {

namespace {
    enum : uint32_t {
        kRegionBase = 0x02C,
        kFbWCtrl = 0x048,
        kFpuParamCfg = 0x07C,
        kIspBackgroundDepth = 0x088,
        kIspFeedCfg = 0x098,
        kFbRCtrl = 0x044,
        kFbRSize = 0x05C,
        kSpgLoad = 0x0D8,
        kPalRamCtrl = 0x108,
    };
    float F(uint32_t bits) {
        return std::bit_cast<float>(bits);
    }
    struct Uv {
        float u = 0, v = 0;
    };
    // The texels stepped over for a pixel, in sixteenths: the triangle's area in texels against its area in pixels
    unsigned Step(const RenderTime::Prim &p, const Uv uv[3], uint32_t tsp) {
        const float w = static_cast<float>(8u << ((tsp >> 3) & 7)), h = static_cast<float>(8u << (tsp & 7));
        const float xy = std::fabs((p.x[1] - p.x[0]) * (p.y[2] - p.y[0]) - (p.x[2] - p.x[0]) * (p.y[1] - p.y[0]));
        const float texels = std::fabs((uv[1].u - uv[0].u) * (uv[2].v - uv[0].v) - (uv[2].u - uv[0].u) * (uv[1].v - uv[0].v)) * w * h;
        const float ratio = texels / xy; // (a triangle of no area: not a number, or infinite)
        return ratio >= 0 && ratio < 64.0f ? static_cast<unsigned>(std::sqrt(ratio) * 16.0f) : ratio >= 64.0f ? 128 : 16;
    }
} // namespace

// (the tiles a primitive's box is in, as places on the screen)
void RenderTime::Box(Item &item, const float *x, const float *y, unsigned corners) {
    float x0 = x[0], x1 = x[0], y0 = y[0], y1 = y[0];
    for (unsigned i = 1; i < corners; i++) {
        x0 = std::min(x0, x[i]), x1 = std::max(x1, x[i]), y0 = std::min(y0, y[i]), y1 = std::max(y1, y[i]);
    }
    if (!(x1 >= 0 && y1 >= 0 && x0 < 2048 && y0 < 2048)) {
        item.tx0 = -1; // (off the screen, or not numbers)
        return;
    }
    item.tx0 = static_cast<int16_t>(static_cast<int>(std::max(x0, 0.0f)) / 32), item.tx1 = static_cast<int16_t>(static_cast<int>(std::min(x1, 2047.0f)) / 32);
    item.ty0 = static_cast<int16_t>(static_cast<int>(std::max(y0, 0.0f)) / 32), item.ty1 = static_cast<int16_t>(static_cast<int>(std::min(y1, 2047.0f)) / 32);
}

RenderTime::Result RenderTime::Scene(const std::vector<uint32_t> &data, const std::array<uint32_t, 0x2000 / 4> &regs, const std::vector<uint8_t> &vram) {
    Begin(regs, vram);
    return Run(data);
}

void RenderTime::Begin(const std::array<uint32_t, 0x2000 / 4> &regs, const std::vector<uint8_t> &vram) {
    const auto reg = [&](uint32_t offset) { return regs[offset >> 2]; };
    const auto word = [&](uint32_t a) {
        uint32_t v;
        std::memcpy(&v, &vram[Pvr::Map32(a)], 4);
        return v;
    };
    backgroundDepth = F(reg(kIspBackgroundDepth) & ~15u);
    writeOut = WriteOutClocks(reg(kFbWCtrl));
    // The display reads its line of the picture, a word a clock: the core waits (about 3 us a line at 16 bits). Where
    // it shows each line twice or 15 kHz lines, it has longer between them
    lineClocks = ((reg(kSpgLoad) & 0x3FF) + 1) * 100 / ((reg(kFbRCtrl) & (1u << 23)) ? 27 : 13);
    displayStall = reg(kFbRCtrl) & 1 ? std::min((reg(kFbRSize) & 0x3FF) + 1, lineClocks / 2) * 15 / 16 : 0;

    // The tiles, as the region array lists them
    const bool six = reg(kFpuParamCfg) & (1u << 21);
    size_t count = 0;
    for (std::vector<uint16_t> &at : m_at) {
        at.clear();
    }
    m_only.fill(-1);
    std::array<uint8_t, 4096> given{}; // (the lists a tile's earlier entry has)
    for (uint32_t at = reg(kRegionBase) & 0xFFFFFC; count < 4096; at += six ? 24 : 20) {
        const uint32_t control = word(at);
        if (m_tiles.size() <= count) {
            m_tiles.emplace_back();
        }
        Tile &t = m_tiles[count];
        t.x = (control >> 2) & 63, t.y = (control >> 8) & 63;
        t.keepDepth = control & (1u << 30);
        t.presorted = six ? (control & (1u << 29)) != 0 : (reg(kIspFeedCfg) & 1) != 0;
        t.noWriteOut = control & (1u << 28);
        t.open = 0;
        const size_t place = static_cast<size_t>(t.y) * 64 + t.x;
        for (unsigned l = 0; l < kLists; l++) {
            t.lists[l].clear();
            if (l < (six ? 5u : 4u) && !(word(at + 4 + l * 4) >> 31) && !(given[place] & (1u << l))) {
                t.open |= 1u << l;
                given[place] |= static_cast<uint8_t>(1u << l);
            }
        }
        m_at[place].push_back(static_cast<uint16_t>(count));
        m_only[place] = m_at[place].size() == 1 ? static_cast<int16_t>(count) : -1;
        count++;
        if (control >> 31) {
            break;
        }
    }
    m_count = count;
    m_palRamCtrl = reg(kPalRamCtrl);
    // (for the soonest time: every tile that clears its depths takes kTileFixed, and a primitive or volume triangle
    // listed in any tile at least 15 clocks of the ISP's, which comes before the other two stages' ends)
    m_tilesFixed = 0;
    for (size_t t = 0; t < count; t++) {
        m_tilesFixed += m_tiles[t].keepDepth ? 0 : kTileFixed;
    }
    for (unsigned l = 0; l < kLists; l++) {
        std::array<uint16_t, 65 * 65> &sum = m_openSum[l];
        for (unsigned y = 0; y < 64; y++) {
            for (unsigned x = 0; x < 64; x++) {
                const size_t place = static_cast<size_t>(y) * 64 + x;
                unsigned here = 0;
                if (m_only[place] >= 0) {
                    here = (m_tiles[m_only[place]].open >> l) & 1;
                } else {
                    for (const uint16_t t : m_at[place]) {
                        here |= (m_tiles[t].open >> l) & 1;
                    }
                }
                sum[(y + 1) * 65 + x + 1] = static_cast<uint16_t>(here + sum[y * 65 + x + 1] + sum[(y + 1) * 65 + x] - sum[y * 65 + x]);
            }
        }
    }
}

RenderTime::Result RenderTime::Run(const std::vector<uint32_t> &data) {
    const size_t count = m_count;
    uint64_t listed = 0, looked = 0; // (primitives and volume triangles in the tiles: a tile each)
    const auto inTiles = [&](const Item &item) {
        if (item.tx0 < 0) {
            return;
        }
        const std::array<uint16_t, 65 * 65> &sum = m_openSum[item.which];
        const int x0 = item.tx0, x1 = item.tx1 + 1, y0 = item.ty0, y1 = item.ty1 + 1;
        // (one tile at each place has the list: as many as it is listed in)
        listed += static_cast<unsigned>(sum[y1 * 65 + x1] - sum[y0 * 65 + x1] - sum[y1 * 65 + x0] + sum[y0 * 65 + x0]);
        if ((++looked & 255) == 0) {
            Soonest(kRenderFixed + m_tilesFixed + listed * kLeast);
        }
    };
    prims.clear();
    m_pending.clear();
    m_items.clear();

    int which = -1;
    uint32_t pcw = 0, isp = 0, tsp = 0, tcw = 0, faceOffset = 0;
    bool faceOffsetSeen = false, sprite = false;
    unsigned strip = 0;
    Prim last;
    Uv uv[3];
    bool offsets[3] = {};
    // (what the primitive just made needs for its costs and its tiles, worked out after: Arrange)
    const auto pending = [&](uint32_t index, bool seen, bool texture) {
        Pending &q = m_pending.emplace_back();
        q.tsp = tsp, q.tcw = tcw, q.seen = seen, q.texture = texture, q.which = static_cast<uint8_t>(which);
        if (texture) {
            for (unsigned i = 0; i < 3; i++) {
                q.u[i] = uv[i].u, q.v[i] = uv[i].v;
            }
        }
        Item &item = m_items.emplace_back();
        item.index = index, item.which = static_cast<uint8_t>(which), item.prim = true;
        const Prim &p = prims[index];
        Box(item, p.x, p.y, p.corners);
        inTiles(item);
    };
    for (size_t at = 0; at + 8 <= data.size();) {
        const uint32_t *d = &data[at];
        const unsigned type = d[0] >> 29;
        unsigned words = 8;
        if (type == 0) {
            which = -1;
        } else if (type == 4 || type == 5) {
            if (which < 0) {
                which = static_cast<int>((d[0] >> 24) & 7);
                which = which > 4 ? 0 : which;
            }
            pcw = d[0];
            sprite = type == 5;
            strip = 0;
            const bool volume = which == kOpaqueVolume || which == kTranslucentVolume;
            // (the TA puts the header's texture, offset, Gouraud and 16-bit UV bits in the ISP word it writes)
            isp = (d[1] & 0xFC3FFFFFu) | ((pcw & 8) << 22) | ((pcw & 4) << 22) | ((pcw & 2) << 22) | ((pcw & 1) << 22);
            tsp = d[2], tcw = d[3];
            const bool offset = (pcw & 12) == 12, twoVolumes = pcw & (1u << 6);
            const unsigned colour = (pcw >> 4) & 3;
            if (!volume && sprite) {
                faceOffset = d[5];
            } else if (!volume && colour == 2 && (offset || twoVolumes)) {
                words = 16;
                if (at + 16 <= data.size()) {
                    faceOffsetSeen = ((d[12] | d[13] | d[14] | d[15]) & 0x7FFFFFFFu) != 0;
                }
            }
        } else if (type == 7 && which >= 0) {
            const bool texture = pcw & 8, offset = (pcw & 12) == 12, twoVolumes = pcw & (1u << 6), uv16 = pcw & 1;
            const unsigned colour = (pcw >> 4) & 3;
            const bool volume = which == kOpaqueVolume || which == kTranslucentVolume;
            if (volume || sprite || (texture && (colour == 1 || twoVolumes))) {
                words = 16;
                if (at + 16 > data.size()) {
                    break;
                }
            }
            const uint32_t index = static_cast<uint32_t>(prims.size());
            if (volume) {
                const float x[3] = {F(d[1]), F(d[4]), F(d[7])}, y[3] = {F(d[2]), F(d[5]), F(d[8])};
                Item &item = m_items.emplace_back();
                item.which = static_cast<uint8_t>(which);
                Box(item, x, y, 3);
                inTiles(item);
            } else if (sprite) {
                // (made in its place in the list: a copy of one just written waits on the writes)
                Prim &p = prims.emplace_back();
                p.isp = isp;
                p.corners = 4;
                for (unsigned i = 0; i < 3; i++) {
                    p.x[i] = F(d[1 + i * 3]), p.y[i] = F(d[2 + i * 3]), p.z[i] = F(d[3 + i * 3]);
                    uv[i] = {F(d[13 + i] & 0xFFFF0000u), F(d[13 + i] << 16)};
                }
                p.x[3] = F(d[10]), p.y[3] = F(d[11]), p.z[3] = p.z[0] + p.z[2] - p.z[1];
                pending(index, offset && faceOffset, texture);
            } else {
                // (the last two corners of the strip kept in `last`, this one the third)
                const unsigned corner = std::min(strip, 2u);
                if (strip >= 3) {
                    for (unsigned i = 0; i < 2; i++) {
                        last.x[i] = last.x[i + 1], last.y[i] = last.y[i + 1], last.z[i] = last.z[i + 1];
                        uv[i] = uv[i + 1], offsets[i] = offsets[i + 1];
                    }
                }
                last.x[corner] = F(d[1]), last.y[corner] = F(d[2]), last.z[corner] = F(d[3]);
                if (texture) {
                    uv[corner] = uv16 ? Uv{F(d[4] & 0xFFFF0000u), F(d[4] << 16)} : Uv{F(d[4]), F(d[5])};
                }
                offsets[corner] = offset && (colour == 0   ? d[7] != 0
                                             : colour == 1 ? ((d[12] | d[13] | d[14] | d[15]) & 0x7FFFFFFFu) != 0
                                                           : faceOffsetSeen && (d[7] & 0x7FFFFFFFu) != 0);
                strip++;
                if (strip >= 3) {
                    Prim &p = prims.emplace_back(last);
                    p.isp = isp;
                    p.corners = 3;
                    p.turned = strip % 2 == 0;
                    p.follows = strip > 3;
                    const bool seen = pcw & 2 ? offsets[0] || offsets[1] || offsets[2] : offsets[2];
                    pending(index, seen, texture);
                }
                if (d[0] & (1u << 28)) {
                    strip = 0;
                }
            }
        }
        at += words;
    }

    Arrange(count, m_palRamCtrl);
    Start();
    if (threads && count > 64) {
        Shared(count);
    } else {
        for (size_t i = 0; i < count; i++) {
            Add(m_tiles[i]);
        }
    }
    return Finish();
}

void RenderTime::Soonest(uint64_t clocks) {
    const uint64_t stalled = Stalled(clocks);
    m_soonest.store(stalled > 90 ? stalled - 90 : 0);
    if (m_waiting.load()) {
        std::lock_guard lock(m_soonMutex);
        m_soonChanged.notify_all();
    }
}

void RenderTime::Launch(const std::vector<uint32_t> &data, int rounding) {
    m_launched = true;
    m_finished.store(false);
    m_soonest.store(0);
    Soonest(kRenderFixed + m_tilesFixed);
    m_beside.Start([this, &data, rounding] {
        std::fesetround(rounding);
        m_result = Run(data);
        {
            std::lock_guard lock(m_soonMutex);
            m_finished.store(true);
        }
        m_soonChanged.notify_all();
    });
}

bool RenderTime::Known(uint64_t clocks) {
    if (m_finished.load()) {
        return true;
    }
    if (m_soonest.load() >= clocks) {
        return false;
    }
    std::unique_lock lock(m_soonMutex);
    m_waiting.store(true);
    m_soonChanged.wait(lock, [&] { return m_finished.load() || m_soonest.load() >= clocks; });
    m_waiting.store(false);
    return m_finished.load();
}

RenderTime::Result RenderTime::Collect() {
    m_beside.Wait();
    m_launched = false;
    return m_result;
}

// The primitives' costs, and each one (and each volume triangle) listed in its tiles in the parameters' order. Shared
// out: the costs by runs of primitives, the lists by bands of the tiles' rows (each tile's lists made by one thread,
// in order)
void RenderTime::Arrange(size_t count, uint32_t palRamCtrl) {
    const unsigned parts = threads && m_items.size() > 4096 ? threads + 1 : 1;
    const size_t items = m_items.size();
    Together(parts, [&](unsigned k) {
        for (size_t i = items * k / parts; i < items * (k + 1) / parts; i++) {
            Item &item = m_items[i];
            if (!item.prim) {
                continue;
            }
            Prim &p = prims[item.index];
            const Pending &q = m_pending[item.index];
            unsigned step = 16;
            if (q.texture) {
                const Uv uv[3] = {{q.u[0], q.v[0]}, {q.u[1], q.v[1]}, {q.u[2], q.v[2]}};
                step = Step(p, uv, q.tsp);
            }
            Costs(p, q.tsp, q.tcw, palRamCtrl, q.seen, step, static_cast<List>(q.which));
        }
    });
    int top = 63, bottom = 0;
    for (size_t t = 0; t < count; t++) {
        top = std::min(top, m_tiles[t].y), bottom = std::max(bottom, m_tiles[t].y);
    }
    Together(parts, [&](unsigned k) {
        const int from = top + (bottom - top + 1) * static_cast<int>(k) / static_cast<int>(parts);
        const int to = top + (bottom - top + 1) * static_cast<int>(k + 1) / static_cast<int>(parts); // (rows [from, to))
        if (from >= to) {
            return;
        }
        for (const Item &item : m_items) {
            if (item.tx0 < 0 || item.ty1 < from || item.ty0 >= to) {
                continue;
            }
            for (int ty = std::max<int>(item.ty0, from); ty <= item.ty1 && ty < to; ty++) {
                for (int tx = item.tx0; tx <= item.tx1; tx++) {
                    const size_t place = static_cast<size_t>(ty) * 64 + tx;
                    if (m_only[place] >= 0) { // (most places have one tile)
                        if (m_tiles[m_only[place]].open & (1u << item.which)) {
                            m_tiles[m_only[place]].lists[item.which].push_back(item.index);
                        }
                        continue;
                    }
                    for (const uint16_t t : m_at[place]) {
                        if (m_tiles[t].open & (1u << item.which)) {
                            m_tiles[t].lists[item.which].push_back(item.index);
                        }
                    }
                }
            }
        }
    });
}

} // namespace naomicomp
