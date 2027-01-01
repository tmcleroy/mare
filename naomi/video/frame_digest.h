// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// A frame's scene as one comparable value: for each of the five lists, its triangles in order with their render
// state, vertices and the decoded contents of their textures. The native video interface (the game's graphics library
// handing the port textures and polygons) and the PowerVR model (the TA's lists, video memory) must give the same
// digest for every render: that is the check that lets the native side replace the model (docs/NATIVE.md, video).
#pragma once

#include "ta_scene.h"

#include <cstdint>
#include <cstring>
#include <map>
#include <tuple>

namespace naomicomp {

struct FrameDigest {
    uint64_t lists[5] = {};    // each list's triangles (state, vertices, texture contents)
    uint32_t triangles[5] = {};
    uint32_t textures = 0;     // distinct textures used
    bool operator==(const FrameDigest &o) const {
        return std::memcmp(lists, o.lists, sizeof lists) == 0 && std::memcmp(triangles, o.triangles, sizeof triangles) == 0;
    }
};

namespace digest {
    inline void Mix(uint64_t &h, uint64_t v) {
        h = (h ^ v) * 0x100000001B3ull;
        h ^= h >> 29;
    }
    inline void MixFloat(uint64_t &h, float f) {
        uint32_t bits;
        std::memcpy(&bits, &f, 4);
        Mix(h, bits);
    }
} // namespace digest

// (texture contents are hashed decoded, through the scene's own Texel: how a producer stores a texture does not matter,
// only what it shows)
inline FrameDigest DigestScene(const ta::Scene &scene) {
    using namespace digest;
    FrameDigest d;
    std::map<std::tuple<uint32_t, uint32_t, unsigned, unsigned, unsigned, unsigned, bool, bool>, uint64_t> textures;
    auto textureHash = [&](const ta::Texture &t) {
        const auto key = std::make_tuple(t.address, t.codebook, t.format, t.width, t.height, t.paletteBase, t.twiddled, t.vq);
        if (const auto it = textures.find(key); it != textures.end()) {
            return it->second;
        }
        uint64_t h = 1469598103934665603ull;
        Mix(h, (static_cast<uint64_t>(t.width) << 32) | t.height);
        for (unsigned y = 0; y < t.height; y++) {
            for (unsigned x = 0; x < t.width; x++) {
                Mix(h, scene.Texel(t, x, y));
            }
        }
        textures[key] = h;
        return h;
    };
    for (int list = 0; list < 5; list++) {
        uint64_t h = 1469598103934665603ull;
        for (const ta::Triangle &tri : scene.lists[list]) {
            const ta::Params &p = scene.params[tri.params];
            Mix(h, (static_cast<uint64_t>(p.isp) << 32) | p.tsp);
            Mix(h, p.texture ? textureHash(p.tex) : 0);
            if (p.texture) {
                Mix(h, (p.tex.clampU ? 1 : 0) | (p.tex.clampV ? 2 : 0) | (p.tex.flipU ? 4 : 0) | (p.tex.flipV ? 8 : 0) | (p.tex.bilinear ? 16 : 0));
            }
            for (const ta::Vertex &v : tri.v) {
                MixFloat(h, v.x);
                MixFloat(h, v.y);
                MixFloat(h, v.z);
                MixFloat(h, v.u);
                MixFloat(h, v.v);
                MixFloat(h, v.base.a), MixFloat(h, v.base.r), MixFloat(h, v.base.g), MixFloat(h, v.base.b);
                MixFloat(h, v.offset.a), MixFloat(h, v.offset.r), MixFloat(h, v.offset.g), MixFloat(h, v.offset.b);
            }
        }
        d.lists[list] = h;
        d.triangles[list] = static_cast<uint32_t>(scene.lists[list].size());
    }
    d.textures = static_cast<uint32_t>(textures.size());
    return d;
}

} // namespace naomicomp
