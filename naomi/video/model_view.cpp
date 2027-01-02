// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The model viewer's picture (model_view.h)
#include "model_view.h"

#include "soft_render.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace naomicomp::video {

namespace {
    constexpr uint32_t kEndOfStrip = 1u << 28;
    float F(uint32_t bits) {
        return std::bit_cast<float>(bits);
    }
    uint32_t W(float value) {
        return std::bit_cast<uint32_t>(value);
    }

    // The lists a polygon at a time: a header (and the user clip it is under) with one strip or sprite
    struct Reader {
        const std::vector<uint32_t> &data;
        size_t at = 0;
        int list = -1;
        size_t header = 0;
        unsigned headerWords = 8;
        const uint32_t *clip = nullptr;
        unsigned clipMode = 0;
        bool sprite = false, volume = false; // (a sprite; a modifier volume's list)
        // The last face colours a header gave (its colour type 2), which later headers (type 3) go on with, whether or not
        // anything was drawn under it: the base one, and the offset or the second volume's
        uint32_t face[8] = {};
        int count = 0;
        // What came: a polygon (its vertices' first word and the word after its last), a list's end, or nothing more
        enum What { Poly, EndOfList, End } what = End;
        size_t first = 0, end = 0;
        unsigned vertexWords = 8;

        explicit Reader(const std::vector<uint32_t> &d)
            : data(d) {}

        bool Next() {
            while (at + 8 <= data.size()) {
                const uint32_t *d = &data[at];
                const unsigned type = d[0] >> 29;
                if (type == 0) {
                    at += 8;
                    if (list < 0) {
                        continue;
                    }
                    what = EndOfList;
                    return true;
                }
                if (type == 1) {
                    clip = d;
                    at += 8;
                } else if (type == 4 || type == 5) {
                    if (list < 0) {
                        list = static_cast<int>((d[0] >> 24) & 7);
                        list = list > 4 ? 0 : list;
                    }
                    header = at;
                    sprite = type == 5;
                    volume = list == 1 || list == 3;
                    if (d[0] & (1u << 23)) {
                        clipMode = (d[0] >> 16) & 3;
                    }
                    const bool texture = d[0] & 8, offset = texture && (d[0] & 4), two = d[0] & (1u << 6);
                    const unsigned colour = (d[0] >> 4) & 3;
                    headerWords = !sprite && !volume && colour == 2 && (offset || two) ? 16 : 8;
                    vertexWords = sprite || volume || (texture && (colour == 1 || two)) ? 16 : 8;
                    if (!sprite && !volume && colour == 2) {
                        std::copy_n(d + (headerWords == 16 ? 8 : 4), headerWords == 16 ? 8 : 4, face);
                    }
                    at += headerWords;
                } else if (type == 7 && list >= 0) {
                    first = at;
                    while (at + vertexWords <= data.size() && (data[at] >> 29) == 7) {
                        const bool last = sprite || (data[at] & kEndOfStrip);
                        at += vertexWords;
                        if (last) {
                            break;
                        }
                    }
                    if (at == first) { // (cut short)
                        at = data.size();
                        break;
                    }
                    end = at;
                    what = Poly;
                    return true;
                } else {
                    at += 8;
                }
            }
            what = End;
            return false;
        }
        // The header as one that needs none before it: with its own face colours, where it goes on with the last ones
        void AddHeader(std::vector<uint32_t> &out) const {
            const uint32_t *h = &data[header];
            const size_t to = out.size();
            out.insert(out.end(), h, h + headerWords);
            if (sprite || volume || ((h[0] >> 4) & 3) != 3) {
                return;
            }
            out[to] = (out[to] & ~(3u << 4)) | 2u << 4;
            if ((h[0] & (1u << 6)) || ((h[0] & 8) && (h[0] & 4))) {
                out.insert(out.end(), face, face + 8);
            } else {
                std::copy_n(face, 4, out.begin() + static_cast<std::ptrdiff_t>(to) + 4);
            }
        }
        ModelPoly Make() {
            const uint32_t *h = &data[header];
            ModelPoly p;
            p.list = list;
            p.pcw = h[0], p.isp = h[1], p.tsp = h[2], p.tcw = h[3];
            p.word = static_cast<uint32_t>(first);
            p.index = count++;
            p.left = p.top = 1e9f;
            p.right = p.bottom = -1e9f;
            p.furthest = 1e30f;
            p.nearest = -1e30f;
            const auto corner = [&](float x, float y) {
                p.left = std::min(p.left, x), p.right = std::max(p.right, x);
                p.top = std::min(p.top, y), p.bottom = std::max(p.bottom, y);
            };
            const auto depth = [&](float z) {
                p.furthest = std::min(p.furthest, z), p.nearest = std::max(p.nearest, z);
            };
            if (sprite) {
                const uint32_t *d = &data[first];
                for (int i = 0; i < 4; i++) {
                    corner(F(d[1 + 3 * i]), F(d[2 + 3 * i]));
                    if (i < 3) {
                        depth(F(d[3 + 3 * i]));
                    }
                }
                p.colour = h[4];
            } else {
                for (size_t v = first; v < end; v += vertexWords) {
                    corner(F(data[v + 1]), F(data[v + 2]));
                    depth(F(data[v + 3]));
                }
                p.colour = data[first + 6];
            }
            return p;
        }
    };

    bool OnPicture(float left, float top, float right, float bottom) {
        return right > 0 && bottom > 0 && left < 640 && top < 480;
    }

    // A flat polygon of one colour over the whole picture and well past it, at a depth
    void AddPlain(std::vector<uint32_t> &out, int list, float z, uint32_t colour) {
        const uint32_t header[8] = {0x80840000u | static_cast<uint32_t>(list) << 24, 0xE0000000u /* always */, 0x20800000u /* source alone, no fog */, 0, 0, 0, 0, 0};
        out.insert(out.end(), header, header + 8);
        const float corners[4][2] = {{-1000, -1000}, {2000, -1000}, {-1000, 2000}, {2000, 2000}};
        for (int i = 0; i < 4; i++) {
            const uint32_t vertex[8] = {0xE0000000u | (i == 3 ? kEndOfStrip : 0), W(corners[i][0]), W(corners[i][1]), W(z), 0, 0, colour, 0};
            out.insert(out.end(), vertex, vertex + 8);
        }
    }
} // namespace

void KeepPortraits(const std::vector<uint32_t> &data, std::vector<uint32_t> &out, const uint32_t *original,
                   uint32_t *palette, bool (*portrait)(const ModelPoly &)) {
    // Only borrow rows no texture in this picture uses. Leave the original list alone for the board and its clock.
    uint64_t freeRows = ~uint64_t{0};
    std::vector<size_t> headers;
    for (Reader r(data); r.Next();) {
        if (r.what != Reader::Poly) {
            r.list = -1;
            continue;
        }
        const ModelPoly p = r.Make();
        if (!p.Textured()) {
            continue;
        }
        if (p.Format() == 6) {
            freeRows &= ~(uint64_t{0xFFFF} << (p.Palette() / 16));
        } else if (p.Format() == 5) {
            const unsigned at = p.Palette();
            freeRows &= ~(uint64_t{1} << (at / 16));
            if (portrait(p) && !std::equal(original + at, original + at + 16, palette + at)) {
                headers.push_back(r.header + 3);
            }
        }
    }
    if (headers.empty() || !freeRows) {
        return;
    }
    out = data;
    unsigned remap[64] = {};
    for (size_t header : headers) {
        const unsigned row = (data[header] >> 21) & 63;
        if (!remap[row]) {
            if (!freeRows) {
                continue;
            }
            const unsigned spare = 63u - static_cast<unsigned>(std::countl_zero(freeRows));
            freeRows &= ~(uint64_t{1} << spare);
            std::copy_n(original + row * 16, 16, palette + spare * 16);
            remap[row] = spare + 1;
        }
        out[header] = (data[header] & ~(63u << 21)) | ((remap[row] - 1) << 21);
    }
}

std::vector<uint32_t> ModelScene(const std::vector<uint32_t> &data, const ModelView &view, int &seen) {
    seen = 0;
    // What each polygon is, and how deep the stage and the character are
    std::vector<ModelPart> parts;
    float stageNear = 1e-6f, modelFar = 1e30f;
    bool lists[5] = {};
    for (Reader r(data); r.Next();) {
        lists[r.list] = true;
        if (r.what != Reader::Poly) {
            r.list = -1;
            continue;
        }
        const ModelPoly p = r.Make();
        const ModelPart part = r.volume ? ModelPart::Hidden : view.part(p);
        parts.push_back(part);
        if (part == ModelPart::Model) {
            if (p.furthest > 0) {
                modelFar = std::min(modelFar, p.furthest);
            }
        } else if (part != ModelPart::Hidden) {
            stageNear = std::max(stageNear, p.nearest);
        }
    }
    if (view.plain) {
        stageNear = 1;
    }
    // (in front of all of the stage: its depths times a power of two, which keeps every bit of them and so their order)
    float front = 1;
    while (modelFar < 1e29f && modelFar * front <= stageNear * 1.01f && front < 1e30f) {
        front *= 2;
    }
    const auto moveX = [&](uint32_t x) { return W(view.toX + (F(x) - view.fromX) * view.scale); };
    const auto moveY = [&](uint32_t y) { return W(view.toY + (F(y) - view.fromY) * view.scale); };

    std::vector<uint32_t> out, models;
    out.reserve(data.size() + 64);
    bool plainDone = !view.plain;
    const int plainList = lists[0] ? 0 : lists[4] ? 4 : 2;
    const uint32_t *clipOut = nullptr; // (the user clip last written)
    size_t number = 0;
    int open = -1;
    const auto endList = [&] {
        out.insert(out.end(), models.begin(), models.end());
        models.clear();
        out.insert(out.end(), 8, 0u);
        open = -1;
    };
    for (Reader r(data); r.Next();) {
        if (open < 0) {
            open = r.list;
            if (!plainDone && r.list == plainList) {
                AddPlain(out, plainList, 1, view.plainColour);
                plainDone = true;
            }
        }
        if (r.what != Reader::Poly) {
            r.list = -1;
            endList();
            continue;
        }
        const ModelPart part = parts[number++];
        if (part == ModelPart::Hidden) {
            continue;
        }
        if (part != ModelPart::Model) {
            if (view.plain || !view.stage || (part == ModelPart::Shadow && !view.shadow)) {
                continue;
            }
            if (r.clipMode >= 2 && r.clip && r.clip != clipOut) {
                out.insert(out.end(), r.clip, r.clip + 8);
                clipOut = r.clip;
            }
            const size_t to = out.size();
            r.AddHeader(out);
            out[to] = (out[to] & ~(3u << 16)) | (1u << 23) | r.clipMode << 16; // (its clip said, whatever came before it)
            out.insert(out.end(), data.begin() + static_cast<std::ptrdiff_t>(r.first), data.begin() + static_cast<std::ptrdiff_t>(r.end));
            continue;
        }
        // (the character's, kept for the list's end: after everything of the stage's in it)
        const size_t to = models.size();
        r.AddHeader(models);
        models[to] = (models[to] & ~(3u << 16)) | (1u << 23); // (no clip: it is not where the game thinks)
        if (view.scale > 1) {
            models[to + 2] &= ~(3u << 13); // (its texture's pixels square)
        }
        const size_t from = models.size();
        models.insert(models.end(), data.begin() + static_cast<std::ptrdiff_t>(r.first), data.begin() + static_cast<std::ptrdiff_t>(r.end));
        float left = 1e9f, top = 1e9f, right = -1e9f, bottom = -1e9f;
        const auto corner = [&](uint32_t &x, uint32_t &y) {
            x = moveX(x), y = moveY(y);
            left = std::min(left, F(x)), right = std::max(right, F(x));
            top = std::min(top, F(y)), bottom = std::max(bottom, F(y));
        };
        if (r.sprite) {
            for (int i = 0; i < 4; i++) {
                corner(models[from + 1 + 3 * i], models[from + 2 + 3 * i]);
                if (i < 3) {
                    models[from + 3 + 3 * i] = W(F(models[from + 3 + 3 * i]) * front);
                }
            }
        } else {
            for (size_t v = from; v < models.size(); v += r.vertexWords) {
                corner(models[v + 1], models[v + 2]);
                models[v + 3] = W(F(models[v + 3]) * front);
            }
        }
        if (OnPicture(left, top, right, bottom)) {
            seen++;
        } else {
            models.resize(to);
        }
    }
    if (open >= 0) {
        endList();
    }
    return out;
}

void LogModelScene(const std::vector<uint32_t> &data, const ModelView &view, uint64_t render) {
    static const char *wanted = getenv("NAOMICOMP_MODEL_POLYS");
    const char *colon = wanted ? strrchr(wanted, ':') : nullptr;
    if (!colon || strtoull(colon + 1, nullptr, 0) != render) {
        return;
    }
    FILE *f = fopen(std::string(wanted, colon).c_str(), "w");
    if (!f) {
        return;
    }
    static const char *const kParts[] = {"stage", "model", "shadow", "hidden"};
    for (Reader r(data); r.Next();) {
        if (r.what != Reader::Poly) {
            r.list = -1;
            continue;
        }
        const ModelPoly p = r.Make();
        fprintf(f, "%d %s list %d %s tex %06X fmt %u pal %03X tsp %08X pcw %08X z %g %g box %g %g %g %g colour %08X\n", p.index,
                r.volume ? "volume" : view.part ? kParts[static_cast<int>(view.part(p))] : "-", p.list, r.sprite ? "sprite" : "strip",
                p.Textured() ? p.Address() : 0, p.Textured() ? p.Format() : 0, p.Textured() ? p.Palette() : 0, p.tsp, p.pcw,
                static_cast<double>(p.furthest), static_cast<double>(p.nearest), static_cast<double>(p.left), static_cast<double>(p.top),
                static_cast<double>(p.right), static_cast<double>(p.bottom), p.colour);
    }
    fclose(f);
}

ModelPicture DrawModel(const Pvr &pvr, const std::vector<uint32_t> &data, const ModelView &view) {
    // (what covers a pixel, and how much of it, from the two drawings: over black and over white)
    ModelPicture made;
    SoftRenderer::Picture over[2];
    for (int n = 0; n < 2; n++) {
        ModelView alone = view;
        alone.plain = true;
        alone.plainColour = n ? 0xFFFFFFFFu : 0xFF000000u;
        alone.toX = alone.fromX, alone.toY = alone.fromY;
        alone.scale = 1;
        int seen = 0;
        Pvr copy = pvr;
        copy.wide = {};
        copy.regs[ta::kFbWCtrl >> 2] = 6; // (all 8 bits of each colour, no dither)
        copy.renderData = ModelScene(data, alone, seen);
        SoftRenderer renderer;
        renderer.Draw(copy, over[n]);
    }
    made.width = over[0].width;
    made.height = over[0].height;
    made.pixels.resize(over[0].pixels.size());
    for (size_t i = 0; i < made.pixels.size() && i < over[1].pixels.size(); i++) {
        const uint32_t black = over[0].pixels[i], white = over[1].pixels[i];
        int most = 0;
        for (int c = 0; c < 24; c += 8) {
            most = std::max(most, static_cast<int>((white >> c) & 0xFF) - static_cast<int>((black >> c) & 0xFF));
        }
        const int alpha = 255 - most;
        if (!alpha) {
            continue;
        }
        uint32_t pixel = static_cast<uint32_t>(alpha) << 24;
        for (int c = 0; c < 24; c += 8) {
            pixel |= static_cast<uint32_t>(std::min(255, static_cast<int>((black >> c) & 0xFF) * 255 / alpha)) << c;
        }
        made.pixels[i] = pixel;
    }
    return made;
}

std::vector<int16_t> ModelEntries(const Pvr &pvr, const std::vector<uint32_t> &data, const ModelView &view) {
    // Draw only paletted Model polygons with a synthetic ARGB8888 palette encoding (entry + 1) in RGB and binary alpha
    // from the real palette, nearest-neighbor, decal shading, over black (0x00000000).
    ModelView pick = view;
    pick.plain = true;
    pick.plainColour = 0xFF000000u;
    pick.shadow = false;
    pick.part = [&view](const ModelPoly &p) {
        if (!p.Textured() || (p.Format() != 5 && p.Format() != 6)) {
            return ModelPart::Hidden;
        }
        return view.part(p) == ModelPart::Model ? ModelPart::Model : ModelPart::Hidden;
    };
    int seen = 0;
    std::vector<uint32_t> scene = ModelScene(data, pick, seen);
    if (!seen) {
        return {};
    }
    // Force nearest-neighbor filtering, decal-alpha shading (no vertex color modulation), no fog, and straight alpha blend
    for (Reader r(scene); r.Next();) {
        if (r.what != Reader::Poly) {
            r.list = -1;
            continue;
        }
        uint32_t &tsp = scene[r.header + 2];
        if ((scene[r.header] & 8) && !r.volume) { // textured
            tsp &= ~(3u << 13);                   // nearest-neighbor
            tsp = (tsp & ~(3u << 6)) | (2u << 6); // decal alpha
            tsp = (tsp & ~(3u << 22)) | (2u << 22); // no fog
            tsp = (tsp & ~(7u << 29)) | (4u << 29); // src = src_alpha
            tsp = (tsp & ~(7u << 26)) | (5u << 26); // dst = inv_src_alpha
        }
    }
    Pvr copy = pvr;
    copy.wide = {};
    const uint32_t palCtrl = copy.regs[ta::kPalRamCtrl >> 2] & 3;
    copy.regs[ta::kPalRamCtrl >> 2] = 3; // ARGB8888
    for (uint32_t i = 0; i < 1024; i++) {
        const uint32_t raw = pvr.regs[(ta::kPalette >> 2) + i];
        bool opaque = true;
        if (palCtrl == 0) {
            opaque = (raw & 0x8000u) != 0;
        } else if (palCtrl == 2) {
            opaque = (raw & 0xF000u) != 0;
        } else if (palCtrl == 3) {
            opaque = (raw & 0xFF000000u) != 0;
        }
        // SoftRenderer outputs 0xAABBGGRR, so put (i + 1) in low 16 bits (R, G) -> R = low byte, G = high byte
        // In ARGB8888 palette: bits 23:16 = R, bits 15:8 = G, bits 7:0 = B
        const uint32_t code = i + 1;
        copy.regs[(ta::kPalette >> 2) + i] = opaque ? (0xFF000000u | ((code & 0xFFu) << 16) | (((code >> 8) & 0xFFu) << 8)) : 0u;
    }
    copy.regs[ta::kFbWCtrl >> 2] = 6; // 888, no dither
    copy.renderData = std::move(scene);
    SoftRenderer::Picture pic;
    SoftRenderer renderer;
    renderer.Draw(copy, pic);
    std::vector<int16_t> out(static_cast<size_t>(pic.width) * pic.height, -1);
    for (size_t i = 0; i < out.size() && i < pic.pixels.size(); i++) {
        const uint32_t px = pic.pixels[i]; // 0xAABBGGRR -> R = px & 0xFF, G = (px >> 8) & 0xFF
        const uint32_t code = (px & 0xFFu) | (((px >> 8) & 0xFFu) << 8);
        if (code >= 1 && code <= 1024) {
            out[i] = static_cast<int16_t>(code - 1);
        }
    }
    return out;
}

} // namespace naomicomp::video
