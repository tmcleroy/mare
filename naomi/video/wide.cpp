// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
#include "wide.h"

#include "../machine/sh4.h"
#include "ta_scene.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <limits>

namespace naomicomp::video {

void Box::Add(float x, float y) {
    // (vertices behind the camera come out huge: they say nothing about where an element is)
    if (!std::isfinite(x) || !std::isfinite(y) || std::fabs(x) > 1e5f || std::fabs(y) > 1e5f) {
        return;
    }
    if (empty) {
        left = right = x;
        top = bottom = y;
        empty = false;
        return;
    }
    left = std::min(left, x);
    right = std::max(right, x);
    top = std::min(top, y);
    bottom = std::max(bottom, y);
}

void Box::Add(const Box &b) {
    if (!b.empty) {
        Add(b.left, b.top);
        Add(b.right, b.bottom);
    }
}

// `take` called with each piece of words [first, end) (OutputPieces without the list: a NAOMI 2 render has tens of thousands)
template <typename Take>
static void EachPiece(const std::vector<uint32_t> &words, uint32_t first, uint32_t end, Take take) {
    end = std::min<uint32_t>(end, static_cast<uint32_t>(words.size()));
    uint32_t pcw = 0;
    bool sprite = false, modVolume = false;
    auto f = [](uint32_t bits) { return std::bit_cast<float>(bits); };
    Piece piece{first, first, {}};
    uint32_t at = first;
    for (; at + 8 <= end;) {
        const uint32_t *d = &words[at];
        const unsigned type = d[0] >> 29;
        uint32_t size = 8;
        const bool texture = pcw & (1u << 3), volume = pcw & (1u << 6);
        const unsigned colour = (pcw >> 4) & 3;
        bool ends = false;
        if (type == 4 || type == 5) {
            pcw = d[0];
            sprite = type == 5;
            const unsigned list = (pcw >> 24) & 7;
            modVolume = list == 1 || list == 3;
            const bool t = pcw & (1u << 3), offset = t && (pcw & (1u << 2)), v = pcw & (1u << 6);
            if (!sprite && !modVolume && ((pcw >> 4) & 3) == 2 && (offset || v)) {
                size = 16;
            }
        } else if (type == 7) {
            if (modVolume || sprite || (texture && (colour == 1 || volume))) {
                size = 16;
            }
            if (at + size > end) {
                break;
            }
            if (sprite) {
                piece.box.Add(f(d[1]), f(d[2]));
                piece.box.Add(f(d[4]), f(d[5]));
                piece.box.Add(f(d[7]), f(d[8]));
                piece.box.Add(f(d[10]), f(d[11]));
                ends = true;
            } else if (!modVolume) {
                // (the strip's vertices one after another, as Box::Add takes them: a NAOMI 2 picture has a hundred thousand)
                constexpr float kInfinity = std::numeric_limits<float>::infinity();
                Box &box = piece.box;
                float left = box.empty ? kInfinity : box.left, right = box.empty ? -kInfinity : box.right;
                float top = box.empty ? kInfinity : box.top, bottom = box.empty ? -kInfinity : box.bottom;
                for (;;) {
                    d = &words[at];
                    const float x = f(d[1]), y = f(d[2]);
                    if (std::fabs(x) <= 1e5f && std::fabs(y) <= 1e5f) {
                        left = x < left ? x : left, right = right < x ? x : right;
                        top = y < top ? y : top, bottom = bottom < y ? y : bottom;
                    }
                    ends = (d[0] & (1u << 28)) != 0; // (the strip's last vertex)
                    if (ends || at + 2 * size > end || words[at + size] >> 29 != 7) {
                        break;
                    }
                    at += size;
                }
                if (left <= right) {
                    box.left = left, box.right = right, box.top = top, box.bottom = bottom, box.empty = false;
                }
            }
        } else if (type == 0) {
            ends = true; // (a list's end)
        }
        at += size;
        if (ends) {
            piece.end = at;
            take(piece);
            piece = {at, at, {}};
        }
    }
    if (!piece.box.empty) {
        piece.end = std::min(at, end);
        take(piece);
    }
}

std::vector<Piece> OutputPieces(const std::vector<uint32_t> &words, uint32_t first, uint32_t end) {
    std::vector<Piece> pieces;
    EachPiece(words, first, end, [&](const Piece &p) { pieces.push_back(p); });
    return pieces;
}

// (a polygon over exactly the board's whole picture is a flash or a fade over the screen (a hyper combo's darkening, a
// hit's flash): over the wide one. The King of Fighters XI's darkening starts two columns before it)
static bool WholePicture(const Box &b) {
    return !b.empty && b.left <= 0.5f && b.left >= -2 && b.right >= 639.5f && b.right <= 641 && b.top <= 0.5f && b.bottom >= 479.5f;
}

// (video_wide_bands: a band across the board's whole width from its top or to its bottom edge)
static bool AcrossPicture(const Box &b, float margin = 0) {
    return !b.empty && b.left <= 0.5f && b.left >= -2 - margin && b.right >= 639.5f && b.right <= 641 + margin &&
           (b.top <= 0.5f || b.bottom >= 479.5f);
}

std::vector<LibraryCall> PieceCalls(const std::vector<uint32_t> &w, const WideRules &rules, size_t &solid) {
    std::vector<LibraryCall> calls;
    solid = 0;
    uint32_t list = 0; // (a piece without a header of its own: the last's)
    bool world = false; // (the last piece taken is a plain one of the world's)
    const auto within = [](const std::vector<float> &ranges, float z) {
        for (size_t i = 0; i + 1 < ranges.size(); i += 2) {
            if (z >= ranges[i] && z <= ranges[i + 1]) {
                return true;
            }
        }
        return false;
    };
    EachPiece(w, 0, static_cast<uint32_t>(w.size()), [&](const Piece &p) {
        if (p.box.empty) {
            return;
        }
        float depth = 0;
        for (uint32_t at = p.first; at + 8 <= p.end; at += 8) {
            if ((w[at] >> 29) == 7) {
                const float z = std::bit_cast<float>(w[at + 3]);
                depth = z > 0 && std::isfinite(z) ? 1.0f / z : 0.0f;
                break;
            }
        }
        const uint32_t header = w[p.first];
        const bool own = (header >> 29) == 4 || (header >> 29) == 5;
        if (own) {
            list = (header >> 24) & 7;
        }
        solid += list == 0;
        // A piece of the world: at no depth the HUD has, and over no whole picture. MakeWideView only has to know that it
        // parts the HUD's pieces before it from those after, so one stands for a run of them (Initial D's scenes are
        // nearly all such pieces). What it looks at is the piece read alone: the same box if it has a header of its own
        if (!within(rules.hudDepth, depth) && !within(rules.screenDepth, depth) && !within(rules.hudInside, depth) &&
            !within(rules.reachDepth, depth) && !within(rules.reachLeftDepth, depth) && !within(rules.fillDepth, depth)) {
            bool across = false;
            if (own) {
                across = AcrossPicture(p.box);
            } else {
                Box box;
                EachPiece(w, p.first, p.end, [&](const Piece &alone) {
                    box.Add(alone.box);
                    across = across || AcrossPicture(alone.box);
                });
                across = across || AcrossPicture(box);
            }
            if (!across) {
                if (world) {
                    return;
                }
                world = true;
            } else {
                world = false;
            }
        } else {
            world = false;
        }
        LibraryCall c;
        c.kind = CallKind::QuadPut;
        c.f[0] = std::bit_cast<uint32_t>(depth);
        c.r[0] = list;
        c.sceneFirst = p.first;
        c.sceneEnd = p.end;
        c.mapped = c.returned = true;
        calls.push_back(std::move(c));
    });
    return calls;
}

Box OutputBox(const std::vector<uint32_t> &words, uint32_t first, uint32_t end) {
    Box box;
    EachPiece(words, first, end, [&](const Piece &p) { box.Add(p.box); });
    return box;
}

namespace {
    std::vector<uint32_t> Numbers(const std::map<std::string, std::string> &config, const char *key) {
        std::vector<uint32_t> out;
        const auto it = config.find(key);
        if (it == config.end()) {
            return out;
        }
        const char *p = it->second.c_str();
        char *end = nullptr;
        for (;;) {
            const unsigned long v = strtoul(p, &end, 0);
            if (end == p) {
                break;
            }
            out.push_back(static_cast<uint32_t>(v));
            p = end;
            while (*p == ' ' || *p == ':') {
                p++;
            }
        }
        return out;
    }
    // ... and decimals (3.4)
    std::vector<float> Depths(const std::map<std::string, std::string> &config, const char *key) {
        std::vector<float> out;
        const auto it = config.find(key);
        if (it == config.end()) {
            return out;
        }
        const char *p = it->second.c_str();
        for (char *end = nullptr;; p = end) {
            const float v = strtof(p, &end);
            if (end == p) {
                break;
            }
            out.push_back(v);
        }
        return out;
    }
} // namespace

WideRules WideRules::Parse(const std::map<std::string, std::string> &config) {
    WideRules r;
    const std::vector<uint32_t> scene = Numbers(config, "video_wide_scene");
    for (uint32_t a : Numbers(config, "video_wide_scene_calls")) {
        r.sceneCallers.push_back(a & 0x1FFFFFFFu);
    }
    if (const std::vector<uint32_t> solid = Numbers(config, "video_wide_scene_solid"); !solid.empty()) {
        r.sceneSolid = solid[0];
    }
    if (scene.size() < 2 && r.sceneCallers.empty() && !r.sceneSolid) {
        return r;
    }
    for (const char *key : {"video_wide_scene_also", "video_wide_scene_also_2", "video_wide_scene_not"}) {
        if (const std::vector<uint32_t> also = Numbers(config, key); also.size() >= 2) {
            Also a;
            a.address = also[0];
            a.none = std::string(key) == "video_wide_scene_not";
            for (size_t i = 1; i < also.size(); i++) {
                a.values.push_back(static_cast<uint8_t>(also[i]));
            }
            r.also.push_back(std::move(a));
        }
    }
    if (scene.size() >= 2) {
        r.sceneAddress = scene[0];
        for (size_t i = 1; i < scene.size(); i++) {
            r.sceneValues.push_back(static_cast<uint8_t>(scene[i]));
        }
    }
    r.hudDepth = Depths(config, "video_wide_hud_depth");
    r.screenDepth = Depths(config, "video_wide_screen_depth");
    r.hudParts = Depths(config, "video_wide_hud_parts");
    r.reachDepth = Depths(config, "video_wide_reach_depth");
    r.reachLeftDepth = Depths(config, "video_wide_reach_left_depth");
    if (const std::vector<uint32_t> own = Numbers(config, "video_wide_hud_alone"); own.size() == 4) {
        r.alone.Add(static_cast<float>(own[0]), static_cast<float>(own[1]));
        r.alone.Add(static_cast<float>(own[2]), static_cast<float>(own[3]));
    }
    r.fillDepth = Depths(config, "video_wide_fill_depth");
    if (const std::vector<uint32_t> stage = Numbers(config, "video_wide_view"); stage.size() >= 3) {
        r.viewAddress = stage[0];
        // (below 0 in a game whose stage's middle is 0: NeoGeo Battle Coliseum)
        r.viewFirst = static_cast<float>(static_cast<int32_t>(stage[1]));
        r.viewLast = static_cast<float>(static_cast<int32_t>(stage[2]));
        r.viewRate = stage.size() > 3 && stage[3] ? static_cast<float>(stage[3]) / 100.0f : 1.0f;
    }
    if (const std::vector<uint32_t> right = Numbers(config, "video_wide_view_right"); right.size() == 2) {
        r.viewRightAddress = right[0];
        r.viewRightLast = static_cast<float>(static_cast<int32_t>(right[1]));
    }
    if (const auto at = config.find("video_wide_view_at"); at != config.end()) {
        unsigned pointer = 0, offset = 0;
        float first = 0, last = 0;
        if (sscanf(at->second.c_str(), "%x %x %f %f", &pointer, &offset, &first, &last) == 4) {
            r.viewPointer = pointer;
            r.viewOffset = offset;
            r.viewFirst = first;
            r.viewLast = last;
        }
    }
    if (const std::vector<uint32_t> small = Numbers(config, "video_wide_hud_small"); small.size() == 5) {
        for (size_t i = 0; i < 5; i++) {
            r.small[i] = static_cast<float>(small[i]);
        }
        r.haveSmall = true;
    }
    if (const std::vector<uint32_t> band = Numbers(config, "video_wide_middle"); !band.empty()) {
        r.middleBand = static_cast<float>(band[0]);
    }
    if (const std::vector<uint32_t> pieces = Numbers(config, "video_wide_piece_depth"); !pieces.empty()) {
        r.pieceDepth = pieces[0] != 0;
    }
    r.hudInside = Depths(config, "video_wide_hud_inside");
    if (const std::vector<uint32_t> bands = Numbers(config, "video_wide_bands"); !bands.empty()) {
        r.bands = bands[0] != 0;
        r.bandMargin = bands.size() > 1 ? static_cast<float>(bands[1]) : 0.0f;
    }
    const std::vector<uint32_t> walker = Numbers(config, "video_wide_walker");
    if (walker.size() == 2) {
        r.walkerFirst = walker[0] & 0x1FFFFFFFu;
        r.walkerEnd = walker[1] & 0x1FFFFFFFu;
    }
    for (uint32_t n : Numbers(config, "video_wide_hud_layers")) {
        r.hudLayers.push_back(static_cast<uint8_t>(n));
    }
    for (uint32_t n : Numbers(config, "video_wide_screen_layers")) {
        r.screenLayers.push_back(static_cast<uint8_t>(n));
    }
    for (uint32_t a : Numbers(config, "video_wide_hud_text")) {
        r.hudText.push_back(a & 0x1FFFFFFFu);
    }
    const std::vector<uint32_t> centre = Numbers(config, "video_wide_centre");
    if (centre.size() == 4) {
        r.centre.Add(static_cast<float>(centre[0]), static_cast<float>(centre[1]));
        r.centre.Add(static_cast<float>(centre[2]), static_cast<float>(centre[3]));
    }
    r.known = true;
    return r;
}

// (the tallest a HUD element's quad is: Guilty Gear XX's bars' frame is 64 rows)
static constexpr float kHudTallest = 100.0f;

Place WideRules::Of(const LibraryCall &c) const {
    const uint32_t from = c.caller & 0x1FFFFFFFu;
    if (c.kind == CallKind::ModelDraw && from >= walkerFirst && from < walkerEnd) {
        // (the walker's layer: the first byte of its stack, where the call's stack starts)
        const uint8_t layer = static_cast<uint8_t>(c.stack[0]);
        if (std::find(hudLayers.begin(), hudLayers.end(), layer) != hudLayers.end()) {
            return Place::Hud;
        }
        if (std::find(screenLayers.begin(), screenLayers.end(), layer) != screenLayers.end()) {
            return Place::Screen;
        }
    } else if (c.kind == CallKind::QuadPut && std::find(hudText.begin(), hudText.end(), from) != hudText.end()) {
        return Place::Hud;
    } else if (c.kind == CallKind::QuadPut && (!hudDepth.empty() || haveSmall)) {
        // (the quad's four vertices: x, y, z, u, v and two colours each; the first routine of the three takes a
        // rectangle with its depth in fr4 instead)
        const bool quad = c.record.size() >= 28;
        const float z = quad ? c.Float(2) : std::bit_cast<float>(c.f[0]);
        for (size_t i = 0; i + 1 < screenDepth.size(); i += 2) {
            if (z >= screenDepth[i] && z <= screenDepth[i + 1]) {
                return Place::Screen;
            }
        }
        for (size_t i = 0; i + 1 < hudDepth.size(); i += 2) {
            if (z >= hudDepth[i] && z <= hudDepth[i + 1]) {
                // (a tall quad at the HUD's depth is a piece of a picture over the whole screen, a challenger's
                // announcement: across the wide picture with the rest of it, not to an edge)
                float top = quad ? c.Float(1) : 0, bottom = top;
                for (size_t k = 1; quad && k < 4; k++) {
                    top = std::min(top, c.Float(7 * k + 1));
                    bottom = std::max(bottom, c.Float(7 * k + 1));
                }
                return bottom - top > kHudTallest ? Place::Screen : Place::Hud;
            }
        }
        if (quad && haveSmall && z >= small[0] && z <= small[1]) {
            float left = c.Float(0), right = left, top = c.Float(1), bottom = top, v0 = c.Float(4), v1 = v0;
            for (size_t i = 1; i < 4; i++) {
                left = std::min(left, c.Float(7 * i));
                right = std::max(right, c.Float(7 * i));
                top = std::min(top, c.Float(7 * i + 1));
                bottom = std::max(bottom, c.Float(7 * i + 1));
                v0 = std::min(v0, c.Float(7 * i + 4));
                v1 = std::max(v1, c.Float(7 * i + 4));
            }
            const bool atSide = right <= small[2] || left >= 640.0f - small[2];
            if (atSide && bottom <= small[3] && v1 > v0 && (bottom - top) / (v1 - v0) < small[4]) {
                return Place::Hud;
            }
        }
    }
    return Place::World;
}

float WideRules::Slide(const SH4 &cpu) const {
    if (viewPointer) { // (video_wide_view_at)
        uint32_t record = 0;
        std::memcpy(&record, &cpu.ram[viewPointer & (SH4::kRamSize - 4)], 4);
        if ((record & 0x1C000000u) != 0x0C000000u) {
            return 0; // (no record now)
        }
        float at = 0;
        std::memcpy(&at, &cpu.ram[(record + viewOffset) & (SH4::kRamSize - 4)], 4);
        return at >= viewFirst && at <= viewLast ? std::max(at - (viewLast - kWideSide), 0.0f) - std::max(viewFirst + kWideSide - at, 0.0f) : 0.0f;
    }
    if (!viewAddress) {
        return 0;
    }
    int16_t view = 0;
    std::memcpy(&view, &cpu.ram[viewAddress & (SH4::kRamSize - 2)], 2);
    const float left = static_cast<float>(view);
    if (viewRightAddress) { // (video_wide_view_right)
        std::memcpy(&view, &cpu.ram[viewRightAddress & (SH4::kRamSize - 2)], 2);
        const float right = static_cast<float>(view);
        if (right <= left) {
            return 0; // (no view yet)
        }
        const float rate = 640.0f / (right - left);
        return -std::max(kWideSide - rate * (left - viewFirst), 0.0f) + std::max(kWideSide - rate * (viewRightLast - right), 0.0f);
    }
    // (columns wanted past an end: at the first, the world goes left to fill the picture's left side, at the last right)
    return -std::max(kWideSide - viewRate * (left - viewFirst), 0.0f) + std::max(kWideSide - viewRate * (viewLast - left), 0.0f);
}

bool WideRules::WideScene(const SH4 &cpu) const {
    const uint8_t now = cpu.ram[sceneAddress & (SH4::kRamSize - 1)];
    if (!known || !sceneCallers.empty() || (!sceneValues.empty() && std::find(sceneValues.begin(), sceneValues.end(), now) == sceneValues.end())) {
        return false;
    }
    for (const Also &a : also) {
        const uint8_t now = cpu.ram[a.address & (SH4::kRamSize - 1)];
        if ((std::find(a.values.begin(), a.values.end(), now) == a.values.end()) != a.none) {
            return false;
        }
    }
    return true;
}

bool WideRules::WideScene(const SH4 &cpu, const std::vector<LibraryCall> &calls, size_t solid) const {
    if (!known || sceneCallers.empty()) {
        if (sceneSolid && solid < sceneSolid) {
            return false;
        }
        return WideScene(cpu);
    }
    for (const LibraryCall &c : calls) {
        if (c.kind == CallKind::QuadPut && std::find(sceneCallers.begin(), sceneCallers.end(), c.caller & 0x1FFFFFFFu) != sceneCallers.end()) {
            return true;
        }
    }
    return false;
}

bool WideModelTest(SH4 &cpu, void *) {
    if (cpu.Read16(cpu.PC) != 0xF139) {
        return false; // (other code there)
    }
    const uint32_t width = cpu.R[3] + 8;
    const float now = std::bit_cast<float>(cpu.Read32(width));
    if (now == 640.0f) {
        cpu.Write32(width, std::bit_cast<uint32_t>(static_cast<float>(kWideWidth)));
    } else if (now != static_cast<float>(kWideWidth)) { // (wide already: the model's part before this one)
        return false;
    }
    cpu.fr[5] = std::bit_cast<uint32_t>(std::bit_cast<float>(cpu.fr[5]) + static_cast<float>(kWideSide) * std::bit_cast<float>(cpu.fr[4]));
    return false; // (the game's own test goes on)
}

// FB_W_SOF1, by word, and its bit that sends a render into a texture (soft_render.cpp)
static constexpr size_t kFbWSof1 = 0x60 >> 2;
static constexpr uint32_t kToTexture = 0x01000000u;

void MakeWideView(const std::vector<LibraryCall> &calls, Pvr &pvr, const WideRules &rules, bool wideScene, const WideOptions &options,
                  Pvr::WideView &view, float slide) {
    view = {};
    if (!options.on) {
        return;
    }
    view.side = kWideSide;
    view.pillarbox = !wideScene;
    if (view.pillarbox) {
        return;
    }
    view.slide = slide;
    const std::vector<uint32_t> &renderData = pvr.renderData;
    struct Element {
        Box box;
        std::vector<Pvr::WideShift> ranges;
        CallKind kind;
        uint32_t caller, model;
        bool centre = false;
        bool moved = false;
        int part = -1; // (video_wide_hud_parts: the range its depth is in)
    };
    std::vector<Element> elements;
    std::vector<Pvr::WideShift> stretched; // (the world's flashes and the screen's wipes: across the wide picture)
    const float stretch = static_cast<float>(kWideWidth) / 640.0f;
    // (with the render's pieces for calls, a world piece between two HUD pieces parts them: Fist of the North Star's
    // clock frame is drawn with the bars, and the bars' dark part, which touches it, in the translucent list)
    bool parted = false;
    // (video_wide_fill_depth: each range's picture, whole)
    const auto fill = [&](const LibraryCall &c) {
        const float z = std::bit_cast<float>(c.f[0]);
        size_t i = 0;
        while (i + 1 < rules.fillDepth.size() && !(z >= rules.fillDepth[i] && z <= rules.fillDepth[i + 1])) {
            i += 2;
        }
        return i / 2;
    };
    std::vector<Box> filled(rules.pieceDepth ? rules.fillDepth.size() / 2 : 0);
    for (const LibraryCall &c : calls) {
        if (const size_t i = filled.empty() ? 0 : fill(c); i < filled.size()) {
            filled[i].Add(OutputBox(renderData, c.sceneFirst, c.sceneEnd));
        }
    }
    for (const LibraryCall &c : calls) {
        // (with the render's pieces for calls, whatever its depth: Fist of the North Star darkens the screen through a
        // KO at its text's depth)
        const Box pieceBox = rules.pieceDepth && c.sceneEnd > c.sceneFirst ? OutputBox(renderData, c.sceneFirst, c.sceneEnd) : Box{};
        if (const size_t i = filled.empty() ? 0 : fill(c); i < filled.size() && !filled[i].empty) {
            const float edge = static_cast<float>(kWideSide), left = filled[i].left + slide, right = filled[i].right + slide;
            if (filled[i].left <= 0 && filled[i].right >= 640 && (left > -edge || right < 640.0f + edge)) {
                const float to = std::min(left, -edge), scale = (std::max(right, 640.0f + edge) - to) / (right - left);
                stretched.push_back({c.sceneFirst, c.sceneEnd, to - 320 - (filled[i].left - 320) * scale, scale});
            }
            parted = true;
            continue;
        }
        if (rules.pieceDepth && (WholePicture(pieceBox) || (rules.bands && AcrossPicture(pieceBox, rules.bandMargin)))) {
            stretched.push_back({c.sceneFirst, c.sceneEnd, 0, stretch});
            parted = true;
            continue;
        }
        // (video_wide_reach_depth: a stage's last piece drawn out to the picture's right edge, about its left one. As the
        // renderers move a piece: about the board's middle, then over)
        if (const float z = std::bit_cast<float>(c.f[0]); !rules.reachDepth.empty() && !pieceBox.empty && pieceBox.right - pieceBox.left > 8) {
            bool reaches = false;
            for (size_t i = 0; i + 1 < rules.reachDepth.size(); i += 2) {
                reaches = reaches || (z >= rules.reachDepth[i] && z <= rules.reachDepth[i + 1]);
            }
            const float left = pieceBox.left + slide, last = 640.0f + static_cast<float>(kWideSide);
            if (reaches && pieceBox.right > 540 && pieceBox.right + slide < last) {
                const float scale = (last - left) / (pieceBox.right - pieceBox.left);
                stretched.push_back({c.sceneFirst, c.sceneEnd, left - 320 - (pieceBox.left - 320) * scale, scale});
                parted = true;
                continue;
            }
        }
        // (video_wide_reach_left_depth: and its first out to the left edge, about its right one)
        if (const float z = std::bit_cast<float>(c.f[0]); !rules.reachLeftDepth.empty() && !pieceBox.empty && pieceBox.right - pieceBox.left > 8) {
            bool reaches = false;
            for (size_t i = 0; i + 1 < rules.reachLeftDepth.size(); i += 2) {
                reaches = reaches || (z >= rules.reachLeftDepth[i] && z <= rules.reachLeftDepth[i + 1]);
            }
            const float right = pieceBox.right + slide, first = -static_cast<float>(kWideSide);
            if (reaches && pieceBox.left < 0 && pieceBox.left + slide > first) {
                const float scale = (right - first) / (pieceBox.right - pieceBox.left);
                stretched.push_back({c.sceneFirst, c.sceneEnd, right - 320 - (pieceBox.right - 320) * scale, scale});
                parted = true;
                continue;
            }
        }
        Place place = rules.Of(c);
        if (place == Place::World && !rules.hudInside.empty() && !pieceBox.empty && pieceBox.left >= 0 && pieceBox.right <= 640 &&
            pieceBox.top >= 0 && pieceBox.bottom <= 480) {
            // (video_wide_hud_inside: at a depth the HUD shares with the world, the pieces within the board's picture)
            const float z = std::bit_cast<float>(c.f[0]);
            for (size_t i = 0; i + 1 < rules.hudInside.size(); i += 2) {
                if (z >= rules.hudInside[i] && z <= rules.hudInside[i + 1]) {
                    place = Place::Hud;
                }
            }
        }
        if (place != Place::Hud) {
            parted = rules.pieceDepth;
        }
        if (place == Place::World) {
            for (const auto &[first, end] : {std::pair{c.opaqueFirst, c.opaqueEnd}, std::pair{c.mapped ? c.sceneFirst : 0u, c.mapped ? c.sceneEnd : 0u}}) {
                if (end > first) {
                    for (const Piece &p : OutputPieces(renderData, first, end)) {
                        if (WholePicture(p.box)) {
                            stretched.push_back({p.first, p.end, 0, stretch});
                        }
                    }
                }
            }
            continue;
        }
        Element e{{}, {}, c.kind, c.caller, c.kind == CallKind::ModelDraw ? c.r[0] : 0};
        if (rules.pieceDepth) {
            const float z = std::bit_cast<float>(c.f[0]);
            for (size_t i = 0; i + 1 < rules.hudParts.size(); i += 2) {
                if (z >= rules.hudParts[i] && z <= rules.hudParts[i + 1]) {
                    e.part = static_cast<int>(i);
                    break;
                }
            }
        }
        if (!rules.alone.empty && !pieceBox.empty && pieceBox.left >= rules.alone.left && pieceBox.right <= rules.alone.right &&
            pieceBox.top >= rules.alone.top && pieceBox.bottom <= rules.alone.bottom) {
            e.part = -2;
        }
        if (c.opaqueEnd > c.opaqueFirst) {
            e.ranges.push_back({c.opaqueFirst, c.opaqueEnd, 0, 1});
        }
        if (c.mapped && c.sceneEnd > c.sceneFirst) {
            e.ranges.push_back({c.sceneFirst, c.sceneEnd, 0, 1});
        }
        if (place == Place::Screen) {
            // (a wipe across the screen: across the wide one)
            for (Pvr::WideShift &r : e.ranges) {
                r.scale = stretch;
                stretched.push_back(r);
            }
            continue;
        }
        for (const Pvr::WideShift &r : e.ranges) {
            e.box.Add(OutputBox(renderData, r.first, r.end));
        }
        if (e.box.empty) {
            continue;
        }
        // (a run of calls from one place, and of one model for model draws (a bar and its end), that touch or nearly do)
        // (a piece across the middle is an element of its own: Initial D's mirror, next to the time left)
        auto across = [&](const Box &b) { return rules.pieceDepth && b.left < 320 - rules.middleBand && b.right > 320 + rules.middleBand; };
        if (!elements.empty() && !parted && !across(e.box) && !across(elements.back().box)) {
            Element &last = elements.back();
            constexpr float kNear = 16;
            if (last.kind == c.kind && last.caller == c.caller && last.model == e.model && last.part == e.part && e.box.left <= last.box.right + kNear &&
                e.box.right >= last.box.left - kNear && e.box.top <= last.box.bottom + kNear && e.box.bottom >= last.box.top - kNear) {
                last.box.Add(e.box);
                last.ranges.insert(last.ranges.end(), e.ranges.begin(), e.ranges.end());
                continue;
            }
        }
        elements.push_back(std::move(e));
        parted = false;
    }

    // The announcements (ROUND 1, FIGHT, KO, the wipe between rounds) are HUD elements as well (the gauges' layer in
    // both games, drawn from the same place in the walker): told by where they are, a part of one in the middle of the
    // picture (rules.centre)...
    const Box &centre = rules.centre;
    auto meets = [](const Box &a, const Box &b) {
        return !a.empty && !b.empty && a.left < b.right && a.right > b.left && a.top < b.bottom && a.bottom > b.top;
    };
    if (!centre.empty) {
        for (Element &e : elements) {
            for (size_t r = 0; r < e.ranges.size() && !e.centre && meets(e.box, centre); r++) {
                for (const Piece &p : OutputPieces(renderData, e.ranges[r].first, e.ranges[r].end)) {
                    if (meets(p.box, centre)) {
                        e.centre = true;
                        break;
                    }
                }
            }
        }
        // ... and the rest of one: the same model drawn from the same place (the wipe's diamonds, wherever they fly), and
        // an element drawn next to one within the middle's rows (ROUND's 1)
        for (bool grew = true; grew;) {
            grew = false;
            for (size_t k = 0; k < elements.size(); k++) {
                Element &e = elements[k];
                if (e.centre) {
                    continue;
                }
                bool join = false;
                for (const Element &o : elements) {
                    join = join || (o.centre && e.model && o.kind == e.kind && o.caller == e.caller && o.model == e.model);
                }
                if (!join && e.box.top >= centre.top && e.box.bottom <= centre.bottom) {
                    join = (k > 0 && elements[k - 1].centre && elements[k - 1].caller == e.caller) ||
                           (k + 1 < elements.size() && elements[k + 1].centre && elements[k + 1].caller == e.caller);
                }
                if (join) {
                    e.centre = grew = true;
                }
            }
        }
    }

    auto ordered = [](std::vector<Pvr::WideShift> &shifts) {
        std::sort(shifts.begin(), shifts.end(), [](const Pvr::WideShift &a, const Pvr::WideShift &b) { return a.first < b.first; });
        // (calls' outputs never overlap in these games; one that did keeps the first)
        std::vector<Pvr::WideShift> kept;
        for (const Pvr::WideShift &s : shifts) {
            if (kept.empty() || s.first >= kept.back().end) {
                kept.push_back(s);
            }
        }
        shifts.swap(kept);
    };

    view.shifts = stretched;
    if (options.hudToEdges) {
        // Each HUD element to the nearer edge of the picture shown: by its middle, with a band about the picture's
        // middle that stays (the clock)
        const float kMiddle = 320, kBand = rules.middleBand;
        auto side = [&](const Box &b) {
            const float middle = (b.left + b.right) / 2;
            return middle < kMiddle - kBand ? -static_cast<float>(view.side) : middle > kMiddle + kBand ? static_cast<float>(view.side) : 0.0f;
        };
        for (Element &e : elements) {
            if (e.centre) {
                continue; // (an announcement: whole, where it is)
            }
            if (e.box.left < kMiddle - kBand && e.box.right > kMiddle + kBand) {
                if (rules.pieceDepth) {
                    continue; // (pieces, not a call drawing both sides: a line across the middle, kept where it is)
                }
                // (one call drawing both sides (MvC2's HUD frame is one model): its strips, each to its own side)
                for (const Pvr::WideShift &r : e.ranges) {
                    for (const Piece &p : OutputPieces(renderData, r.first, r.end)) {
                        if (const float dx = p.box.empty ? 0.0f : side(p.box); dx != 0 || slide != 0) {
                            view.shifts.push_back({p.first, p.end, dx, 1});
                        }
                    }
                }
                e.moved = true;
                continue;
            }
            const float dx = side(e.box);
            if (dx == 0) {
                continue;
            }
            for (Pvr::WideShift &r : e.ranges) {
                r.dx = dx;
                view.shifts.push_back(r);
            }
            e.moved = true;
        }
    }
    if (slide != 0) {
        // (the HUD does not go with the world: an element left where it is says so)
        for (const Element &e : elements) {
            for (size_t r = 0; r < e.ranges.size() && !e.moved; r++) {
                view.shifts.push_back({e.ranges[r].first, e.ranges[r].end, 0, 1});
            }
        }
    }
    ordered(view.shifts);
    if (pvr.regs[kFbWSof1] & kToTexture) {
        // (into a texture, as wide as the board's picture: the wide scene drawn narrower by as much as the quad that shows
        // it will be stretched; what was stretched here is the last picture put back into this one, as it is)
        view.side = 0;
        view.slide = 0;
        view.squeeze = 1 / stretch;
        for (Pvr::WideShift &s : view.shifts) {
            s.scale *= view.squeeze;
            s.dx *= view.squeeze;
        }
    }
}

bool ShowsTexture(const std::vector<uint32_t> &words, uint32_t base) {
    const uint32_t address = (base & 0x00FFFFFFu) >> 3;
    bool shows = false;
    EachPiece(words, 0, static_cast<uint32_t>(words.size()), [&](const Piece &p) {
        // (a header with no strip after it is followed by the one that counts)
        for (uint32_t at = p.first; at + 8 <= p.end && (words[at] >> 29) != 7; at += 8) {
            const uint32_t *d = &words[at];
            if (((d[0] >> 29) == 4 || (d[0] >> 29) == 5) && (d[0] & (1u << 3)) && (d[3] & 0x1FFFFFu) == address) {
                shows = true;
            }
        }
    });
    return shows;
}

} // namespace naomicomp::video
