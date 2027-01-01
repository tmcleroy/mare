// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// One window layer laid over another of another size, both stretched over the whole window: the gadgets' panels
// (frontend/gadget_panels.h) over the side art's pictures, in both programs (frontend/side_art.h's With, NAOMI's
// naomi/port/main.cpp). Red in the low byte, alpha in the high, not premultiplied.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace port {

// Which parts of a window layer changed since it was last handed on, in its pixels: only those are mixed and sent to the
// graphics card again (a 4K window's whole layer is 8 MB, and the gadgets' numbers and graphs change several times a second)
struct LayerParts {
    struct Part {
        int x, y, w, h;
        bool operator==(const Part &) const = default;
    };
    bool whole = true; // (all of it: a new size, or other pictures)
    std::vector<Part> parts;
    void Add(const Part &part) {
        if (whole || part.w <= 0 || part.h <= 0) {
            return;
        }
        if (parts.size() >= 64) { // (never handed on in all that time)
            Whole();
            return;
        }
        parts.push_back(part);
    }
    void Whole() {
        whole = true;
        parts.clear();
    }
    void Handed() {
        whole = false;
        parts.clear();
    }
    // (whether a layer of this size can be brought up to date by its parts, all of them inside it)
    bool Fit(int w, int h) const {
        return !whole && std::all_of(parts.begin(), parts.end(), [&](const Part &p) { return p.x >= 0 && p.y >= 0 && p.x + p.w <= w && p.y + p.h <= h; });
    }
};

// `over` (gw x gh) on `under` (w x h) into `out` (w x h): each of over's pixels on the block of under's it covers, as
// "over" composites them: where under has nothing, over's pixel as it is. `changed`: the parts of `over` that changed since
// `out` was made with the same `under`, made the parts of `out` they are (none given, or whole: all of it made)
inline void MixLayers(const std::vector<uint32_t> &under, int w, int h, const std::vector<uint32_t> &over, int gw, int gh,
                      std::vector<uint32_t> &out, LayerParts *changed = nullptr) {
    const bool parts = changed && changed->Fit(gw, gh) && out.size() == under.size();
    if (!parts) {
        out = under;
        if (changed) {
            changed->Whole();
        }
    }
    if (over.empty() || gw <= 0 || gh <= 0 || w <= 0 || h <= 0 || under.size() < static_cast<size_t>(w) * h) {
        return;
    }
    std::vector<int> xs(static_cast<size_t>(gw) + 1), ys(static_cast<size_t>(gh) + 1);
    for (int x = 0; x <= gw; x++) {
        xs[x] = std::min(w, static_cast<int>(static_cast<long long>(x) * w / gw));
    }
    for (int y = 0; y <= gh; y++) {
        ys[y] = std::min(h, static_cast<int>(static_cast<long long>(y) * h / gh));
    }
    const auto mix = [&](const LayerParts::Part &part) {
        for (int gy = part.y; gy < part.y + part.h; gy++) {
            for (int gx = part.x; gx < part.x + part.w; gx++) {
                const uint32_t g = over[static_cast<size_t>(gy) * gw + gx];
                const uint32_t a = g >> 24;
                if (!a) {
                    continue;
                }
                for (int y = ys[gy]; y < ys[gy + 1]; y++) {
                    uint32_t *row = out.data() + static_cast<size_t>(y) * w;
                    for (int x = xs[gx]; x < xs[gx + 1]; x++) {
                        const uint32_t b = row[x], ba = b >> 24;
                        // (the usual ones first, the same by the sum below: over nothing, or solid; over what is solid)
                        if (!ba || a == 255) {
                            row[x] = g;
                            continue;
                        }
                        if (ba == 255) {
                            const auto part = [&](int sh) { return (((g >> sh) & 0xFF) * a + ((b >> sh) & 0xFF) * (255 - a)) / 255 << sh; };
                            row[x] = part(0) | part(8) | part(16) | 0xFF000000u;
                            continue;
                        }
                        // (the alpha of both, and each colour weighted by how much of it shows)
                        const uint32_t oa = a + ba * (255 - a) / 255;
                        uint32_t mixed = 0;
                        for (int sh = 0; sh < 24; sh += 8) {
                            const uint32_t c = (((g >> sh) & 0xFF) * a * 255 + ((b >> sh) & 0xFF) * ba * (255 - a)) / (oa * 255);
                            mixed |= std::min<uint32_t>(c, 255) << sh;
                        }
                        row[x] = mixed | (oa << 24);
                    }
                }
            }
        }
    };
    if (!parts) {
        mix({0, 0, gw, gh});
        return;
    }
    for (LayerParts::Part &part : changed->parts) {
        const LayerParts::Part to{xs[part.x], ys[part.y], xs[part.x + part.w] - xs[part.x], ys[part.y + part.h] - ys[part.y]};
        for (int y = to.y; y < to.y + to.h; y++) {
            const auto row = under.begin() + static_cast<std::ptrdiff_t>(y) * w + to.x;
            std::copy(row, row + to.w, out.begin() + static_cast<std::ptrdiff_t>(y) * w + to.x);
        }
        mix(part);
        part = to;
    }
}

} // namespace port
