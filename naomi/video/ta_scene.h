// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// A frame's display lists as the PowerVR2 takes them: the tile accelerator's parameters (Pvr::renderData) read into
// triangles by list with each polygon's ISP/TSP state, and its textures read from video memory (every format: twiddled,
// VQ, palettes, strides, mipmaps). Shared by the software renderer and the GPU renderer.
//
// Facts from the PowerVR2 documentation as MAME's powervr2.cpp describes it (BSD-3-Clause, Olivier Galibert;
// THIRD_PARTY_NOTICES.md).
#pragma once

#include "../machine/pvr.h"
#include "../machine/ta_passes.h"

#include <algorithm>
#include <array>
#include <bit>
#include <bitset>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <map>
#include <vector>

namespace naomicomp::ta {

enum : uint32_t {
    kParamBase = 0x020,
    kFbWCtrl = 0x048,
    kFbWLineStride = 0x04C,
    kFbWSof1 = 0x060,
    kFbXClip = 0x068,
    kFbYClip = 0x06C,
    kIspBackgroundDepth = 0x088,
    kIspBackgroundTag = 0x08C,
    kIspFeedCfg = 0x098,
    kScalerCtl = 0x0F4,
    kYCoeff = 0x118,
    kTextControl = 0x0E4,
    kPalRamCtrl = 0x108,
    kPtAlphaRef = 0x11C,
    kGlobTileClip = 0x13C,
    kPalette = 0x1000,
};

// Where in video memory (32-bit path) the background plane's vertices are: ISP_BACKGND_T's address is counted from
// PARAM_BASE and goes round within its 8 MB. Crazy Taxi keeps one background at 0 for its two buffers' lists, those at
// 0x400000 with a tag of 0x400000: read there, or at 0x800000, nothing is found, and its menus flickered black
inline uint32_t BackgroundAt(uint32_t paramBase, uint32_t tag) {
    return (paramBase & 0x00800000u) | (((paramBase & 0x00F00000u) + ((tag & 0x00FFFFF8u) >> 1)) & 0x007FFFFCu);
}

struct Colour {
    float a = 0, r = 0, g = 0, b = 0;
};
inline Colour Unpack(uint32_t argb) {
    return {((argb >> 24) & 0xFF) / 255.0f, ((argb >> 16) & 0xFF) / 255.0f, ((argb >> 8) & 0xFF) / 255.0f, (argb & 0xFF) / 255.0f};
}
inline float F(uint32_t bits) {
    return std::bit_cast<float>(bits);
}
// The background plane's depth (ISP_BACKGND_D) as the chip compares it: of a small one the low bits are cut off, more the smaller
// it is, down to 0. Samurai Shodown VI's is 0.00001 and its skies are at 0.0000096 to 0.00000996: behind it as written, and in front
// of what the chip makes of it, 0.0000095
inline float BackgroundDepth(uint32_t reg) {
    const uint32_t field = (reg >> 23) & 0xFF, cut = std::max(5, 130 - static_cast<int>(field));
    return F(reg >> 31 ? reg & ~15u : cut > 23 ? 0 : reg & ~((1u << cut) - 1));
}

struct Vertex {
    float x = 0, y = 0, z = 0, u = 0, v = 0;
    Colour base, offset;
};

// How a polygon's texture is read
struct Texture {
    bool on = false;
    uint32_t address = 0, codebook = 0;
    unsigned format = 0;
    bool twiddled = true, vq = false;
    unsigned width = 8, height = 8, stride = 8;
    unsigned paletteBase = 0;
    bool clampU = false, clampV = false, flipU = false, flipV = false;
    bool bilinear = false;
    bool mipmapped = false;
};

struct Params {
    uint32_t isp = 0, tsp = 0, tcw = 0;
    bool texture = false, offset = false, gouraud = true;
    Texture tex;
};

struct Triangle {
    Vertex v[3];
    uint32_t params = 0;
    uint32_t word = 0; // (where the vertex that made it is in the parameters: what level 2 maps calls to)
    uint32_t tiles = 0; // (the tiles it is drawn in: Scene::tileSets)
    bool shadow = false;  // (changes inside a modifier volume: to its second colours and texture, or darker)
    uint32_t inside = 0;  // (those: Scene::insides, from 1)
};

// What a polygon sent with two volumes is inside one
struct Inside {
    uint32_t tsp = 0, tcw = 0;
    Vertex v[3]; // (the texture's coordinates and the colours)
};

// A triangle of a modifier volume, a closed shape that polygons can look different in
struct VolumeTriangle {
    Vertex v[3];
    uint32_t isp = 0;
    uint32_t volume = 0; // (its number)
    uint32_t tiles = 0;
};

// A tile as the region array has it, in the order drawn, and what its lists hold (the numbers of the scene's triangles)
struct RegionEntry {
    int x = 0, y = 0;
    uint32_t control = 0; // (bit 28 not written out, 29 the translucent ones as sent, 30 drawn onto what was there)
    uint32_t has = 0;     // (a bit for each list there is)
    std::vector<uint32_t> lists[5];
};

// A polygon is drawn only in the 32 x 32 tiles whose lists name it: the tile accelerator leaves out those the game's
// user clip does
struct TileSet {
    std::bitset<64 * 64> in; // (row * 64 + column)
    // (a wide picture has columns left of the board's first: a clip to the board's whole width, and what is drawn only
    // outside a clip, go on there)
    bool left = false, right = false;
    int last = 63; // (the board's last column)
    int clip[4] = {0, 0, 63, 63};
    int mode = 0; // (the clip it was made of: 2 inside it, 3 outside)
    bool Has(int x, int y) const {
        x = (x < 0 && left) ? 0 : (x > last && right) ? last : x;
        return x >= 0 && y >= 0 && x < 64 && y < 64 && in[static_cast<size_t>(y) * 64 + static_cast<size_t>(x)];
    }
};

// Morton order for twiddled textures: x in the odd bits, y in the even ones, up to the smaller side
inline uint32_t Twiddle(uint32_t x, uint32_t y, unsigned width, unsigned height) {
    const unsigned small = std::min(width, height);
    uint32_t index = 0;
    for (unsigned bit = 0; (1u << bit) < small; bit++) {
        index |= ((y >> bit) & 1) << (2 * bit);
        index |= ((x >> bit) & 1) << (2 * bit + 1);
    }
    // (the rest of the larger side: whole squares one after another)
    const unsigned shift = std::countr_zero(small);
    if (width > height) {
        index += (x >> shift) * small * small;
    } else if (height > width) {
        index += (y >> shift) * small * small;
    }
    return index;
}

// Twice a triangle's area, below nothing if it goes round the other way. (In doubles: a corner cut off at the eye is hundreds
// of millions of pixels away, and in floats some of those came out turned away)
inline double AreaOf(const Vertex &a, const Vertex &b, const Vertex &c) {
    const double x = a.x, y = a.y;
    return (b.x - x) * (c.y - y) - (c.x - x) * (b.y - y);
}

class Scene {
public:
    Scene(Pvr &pvr)
        : pvr(pvr), textControl(pvr.regs[kTextControl >> 2]) {}
    Scene(Pvr &pvr, uint32_t textControl)
        : pvr(pvr), textControl(textControl) {}
    // (in the room an earlier scene had for its lists: megabytes, found anew by growing for every picture otherwise)
    Scene(Pvr &pvr, Scene &&earlier)
        : Scene(pvr) {
        auto take = [](auto &to, auto &from, size_t keep) {
            from.resize(keep);
            to = std::move(from);
        };
        take(params, earlier.params, 0);
        for (int l = 0; l < 5; l++) {
            take(lists[l], earlier.lists[l], 0);
        }
        for (int which = 0; which < 2; which++) {
            take(volumes[which], earlier.volumes[which], 0);
        }
    }
    Pvr &pvr;
    // (TEXT_CONTROL as it was when the scene was made: Parse reads nothing else of the board, and so can be run while the
    // board goes on)
    uint32_t textControl;
    // (reset for each frame: Parse fills them)
    std::vector<Params> params;
    std::vector<Triangle> lists[5];
    std::vector<TileSet> tileSets{1}; // (the first is every tile, and is not looked at)
    std::vector<Inside> insides{1};         // (the first is none)
    std::vector<VolumeTriangle> volumes[2]; // (over the opaque polygons, over the translucent ones)
    std::vector<uint32_t> volumeModes{0};   // (how each one ends: 1 what is inside, 2 what is outside)
    std::vector<RegionEntry> entries;       // (a captured scene's; none: the region array says the order, the polygons where)
    uint32_t backgroundOrder = 0;           // (as Triangle::word)

    uint8_t Byte(uint32_t a) const {
        return pvr.vram[a & (Pvr::kVramSize - 1)];
    }
    uint16_t Half(uint32_t a) const {
        return static_cast<uint16_t>(Byte(a) | (Byte(a + 1) << 8));
    }
    uint32_t PaletteEntry(unsigned index) const {
        const uint32_t raw = pvr.regs[(kPalette >> 2) + (index & 1023)];
        switch (pvr.regs[kPalRamCtrl >> 2] & 3) {
        case 0: return From1555(static_cast<uint16_t>(raw));
        case 1: return From565(static_cast<uint16_t>(raw));
        case 2: return From4444(static_cast<uint16_t>(raw));
        default: return raw;
        }
    }
    static uint32_t Expand5(uint32_t v) {
        return (v << 3) | (v >> 2);
    }
    static uint32_t From1555(uint16_t c) {
        return ((c & 0x8000) ? 0xFF000000u : 0) | (Expand5((c >> 10) & 31) << 16) | (Expand5((c >> 5) & 31) << 8) | Expand5(c & 31);
    }
    static uint32_t From565(uint16_t c) {
        const uint32_t g = (c >> 5) & 63;
        return 0xFF000000u | (Expand5((c >> 11) & 31) << 16) | (((g << 2) | (g >> 4)) << 8) | Expand5(c & 31);
    }
    static uint32_t From4444(uint16_t c) {
        return (((c >> 12) & 15) * 0x11u << 24) | (((c >> 8) & 15) * 0x11u << 16) | (((c >> 4) & 15) * 0x11u << 8) | ((c & 15) * 0x11u);
    }
    // (as a console's chip makes it: its cuts, then each channel held to 0-255)
    static uint32_t FromYuv(int y, int u, int v) {
        u -= 128, v -= 128;
        const int tu = u + (u >> 2) + (u >> 3), tv = v + (v >> 2) + (v >> 3);
        auto clamp = [](int value) { return static_cast<uint32_t>(std::clamp(value, 0, 255)); };
        return 0xFF000000u | (clamp(y + tv) << 16) | (clamp(y - (tu >> 2) - (tv >> 1)) << 8) | clamp(y + tu + (tu >> 2));
    }
    static uint32_t FromYuv(uint16_t c1, uint16_t c2, unsigned x) {
        return FromYuv((x & 1) ? (c2 >> 8) : (c1 >> 8), c1 & 0xFF, c2 & 0xFF);
    }

    // A twiddled texture's texel by its place in the order they are kept, `start` the texture's address: a palette
    // format's number, the others' 16 bits. (Compressed: a byte picks 64 bits from the code book)
    uint32_t Kept(const Texture &t, uint32_t start, uint32_t index) const {
        const unsigned bits = t.format == 5 ? 4 : t.format == 6 ? 8 : 16, perWord = 64 / bits;
        uint32_t word = start + (index / perWord) * 8;
        if (t.vq) {
            word = start + Byte(start + 0x800 + index / perWord) * 8u;
        }
        const uint32_t lane = index % perWord;
        return bits == 16 ? Half(word + lane * 2) : bits == 8 ? Byte(word + lane) : (Byte(word + lane / 2) >> ((lane & 1) * 4)) & 15;
    }

    // One texel (x, y already wrapped), 0xAARRGGBB
    uint32_t Texel(const Texture &t, unsigned x, unsigned y) const {
        if (t.vq) {
            const uint32_t index = Byte(t.address + Twiddle(x >> 1, y >> 1, t.width / 2, t.height / 2));
            const uint32_t sub = Twiddle(x & 1, y & 1, 2, 2);
            const uint32_t entry = t.codebook + index * 8;
            if (t.format == 5 || t.format == 6) {
                const uint8_t c = Byte(entry + sub);
                return PaletteEntry(t.paletteBase + (t.format == 5 ? (c & 15) : c));
            }
            return Convert(t.format, Half(entry + sub * 2), Half(entry + (sub ^ 1) * 2), x);
        }
        if (t.format == 5) {
            const uint32_t off = Twiddle(x, y, t.width, t.height);
            const uint8_t c = Byte(t.address + (off >> 1));
            return PaletteEntry(t.paletteBase + ((c >> ((off & 1) * 4)) & 15));
        }
        if (t.format == 6) {
            return PaletteEntry(t.paletteBase + Byte(t.address + Twiddle(x, y, t.width, t.height)));
        }
        uint32_t at;
        if (t.twiddled) {
            at = t.address + Twiddle(x, y, t.width, t.height) * 2;
        } else {
            at = t.address + (y * t.stride + x) * 2;
        }
        if (t.format == 3) {
            // YUV422: two texels share their U and V (in twiddled order, the pair is x and x^1 in the same row)
            const uint32_t first = t.twiddled ? t.address + Twiddle(x & ~1u, y, t.width, t.height) * 2 : t.address + (y * t.stride + (x & ~1u)) * 2;
            const uint32_t second = t.twiddled ? t.address + Twiddle(x | 1u, y, t.width, t.height) * 2 : first + 2;
            return FromYuv(Half(first), Half(second), x);
        }
        return Convert(t.format, Half(at), 0, x);
    }
    // The whole texture as bytes R, G, B, A: what Texel gives for each, its places in memory and its palette looked up once
    // (Samurai Shodown VI writes its scenery anew each frame: 32 of a frame's 44 ms on a Steam Deck went into Texel)
    // (rows `from` to `to` - 1 of it)
    void ReadOut(const Texture &t, uint32_t *out, unsigned from, unsigned to) const {
        auto swapped = [](uint32_t c) { return (c & 0xFF00FF00u) | ((c >> 16) & 0xFF) | ((c & 0xFF) << 16); };
        std::vector<uint32_t> across(t.width), down(t.height);
        const unsigned part = t.vq ? 1 : 0; // (compressed: a place is that of 2 x 2 texels)
        const bool inOrder = t.vq || t.twiddled || t.format == 5 || t.format == 6;
        for (unsigned x = 0; x < t.width; x++) {
            across[x] = inOrder ? Twiddle(x >> part, 0, t.width >> part, t.height >> part) : x;
        }
        for (unsigned y = 0; y < t.height; y++) {
            down[y] = inOrder ? Twiddle(0, y >> part, t.width >> part, t.height >> part) : y * t.stride;
        }
        uint32_t palette[256];
        if (t.format == 5 || t.format == 6) {
            for (unsigned i = 0; i < (t.format == 5 ? 16u : 256u); i++) {
                palette[i] = swapped(PaletteEntry(t.paletteBase + i));
            }
        }
        for (unsigned y = from; y < to; y++) {
            uint32_t *row = out + static_cast<size_t>(y) * t.width;
            if (t.vq) {
                for (unsigned x = 0; x < t.width; x++) {
                    const uint32_t entry = t.codebook + Byte(t.address + down[y] + across[x]) * 8u, sub = (y & 1) | (x & 1) << 1;
                    row[x] = t.format == 5 ? palette[Byte(entry + sub) & 15] : t.format == 6 ? palette[Byte(entry + sub)] : swapped(Convert(t.format, Half(entry + sub * 2), 0, x));
                }
            } else if (t.format == 5) {
                for (unsigned x = 0; x < t.width; x++) {
                    const uint32_t at = down[y] + across[x];
                    row[x] = palette[(Byte(t.address + (at >> 1)) >> ((at & 1) * 4)) & 15];
                }
            } else if (t.format == 6) {
                for (unsigned x = 0; x < t.width; x++) {
                    row[x] = palette[Byte(t.address + down[y] + across[x])];
                }
            } else if (t.format == 3) {
                for (unsigned x = 0; x < t.width; x++) {
                    row[x] = swapped(FromYuv(Half(t.address + (down[y] + across[x & ~1u]) * 2), Half(t.address + (down[y] + across[x | 1u]) * 2), x));
                }
            } else {
                for (unsigned x = 0; x < t.width; x++) {
                    row[x] = swapped(Convert(t.format, Half(t.address + (down[y] + across[x]) * 2), 0, x));
                }
            }
        }
    }
    static uint32_t Convert(unsigned format, uint16_t c, uint16_t, unsigned) {
        switch (format) {
        case 1: return From565(c);
        case 2: return From4444(c);
        case 4: return 0xFFFFFFFFu; // (bump maps: lit white, for now)
        default: return From1555(c);
        }
    }
    static unsigned Wrap(int i, unsigned size, bool clamp, bool flip) {
        if (clamp) {
            return static_cast<unsigned>(std::clamp(i, 0, static_cast<int>(size) - 1));
        }
        if (flip && (i & static_cast<int>(size))) {
            i = ~i;
        }
        return static_cast<unsigned>(i) & (size - 1);
    }
    Colour Sample(const Texture &t, float u, float v) const {
        const float fu = u * t.width, fv = v * t.height;
        if (!t.bilinear) {
            const unsigned x = Wrap(static_cast<int>(std::floor(fu)), t.width, t.clampU, t.flipU);
            const unsigned y = Wrap(static_cast<int>(std::floor(fv)), t.height, t.clampV, t.flipV);
            return Unpack(Texel(t, x, y));
        }
        const float bu = fu - 0.5f, bv = fv - 0.5f;
        const int x0 = static_cast<int>(std::floor(bu)), y0 = static_cast<int>(std::floor(bv));
        const float wx = bu - x0, wy = bv - y0;
        const unsigned xa = Wrap(x0, t.width, t.clampU, t.flipU), xb = Wrap(x0 + 1, t.width, t.clampU, t.flipU);
        const unsigned ya = Wrap(y0, t.height, t.clampV, t.flipV), yb = Wrap(y0 + 1, t.height, t.clampV, t.flipV);
        const Colour c00 = Unpack(Texel(t, xa, ya)), c10 = Unpack(Texel(t, xb, ya));
        const Colour c01 = Unpack(Texel(t, xa, yb)), c11 = Unpack(Texel(t, xb, yb));
        auto mix = [&](float a, float b, float c, float d) {
            return (a * (1 - wx) + b * wx) * (1 - wy) + (c * (1 - wx) + d * wx) * wy;
        };
        return {mix(c00.a, c10.a, c01.a, c11.a), mix(c00.r, c10.r, c01.r, c11.r), mix(c00.g, c10.g, c01.g, c11.g),
                mix(c00.b, c10.b, c01.b, c11.b)};
    }

    Texture MakeTexture(uint32_t tsp, uint32_t tcw) const {
        Texture t;
        t.on = true;
        t.format = (tcw >> 27) & 7;
        t.vq = tcw & (1u << 30);
        const bool palette = t.format == 5 || t.format == 6;
        t.twiddled = palette || !(tcw & (1u << 26));
        bool mip = (tcw & (1u << 31)) && t.twiddled;
        unsigned sizes = tsp & 0x3F;
        if (mip) {
            sizes = (sizes & 0x38) | ((sizes & 0x38) >> 3);
        }
        t.width = 8u << ((sizes >> 3) & 7);
        t.height = 8u << (sizes & 7);
        t.mipmapped = mip;
        t.stride = (!t.twiddled && (tcw & (1u << 25))) ? (textControl & 0x1F) << 5 : t.width;
        t.address = (tcw & 0x1FFFFF) << 3;
        t.codebook = t.address;
        if (t.format == 5) {
            t.paletteBase = ((tcw >> 21) & 0x3F) << 4;
        } else if (t.format == 6) {
            t.paletteBase = ((tcw >> 21) & 0x30) << 4;
        }
        if (t.vq) {
            t.address += 0x800;
        }
        if (mip) {
            static const uint32_t k48[8] = {0x00018, 0x00058, 0x00158, 0x00558, 0x01558, 0x05558, 0x15558, 0x55558};
            static const uint32_t kPlain[8] = {0x00030, 0x000B0, 0x002B0, 0x00AB0, 0x02AB0, 0x0AAB0, 0x2AAB0, 0xAAAB0};
            static const uint32_t kVq[8] = {0x00006, 0x00016, 0x00056, 0x00156, 0x00556, 0x01556, 0x05556, 0x15556};
            const unsigned level = sizes & 7;
            if (t.vq) {
                t.address += kVq[level];
            } else if (t.format == 5) {
                t.address += k48[level] >> 1;
            } else if (t.format == 6) {
                t.address += k48[level];
            } else {
                t.address += kPlain[level];
            }
        }
        t.clampU = tsp & (1u << 16);
        t.clampV = tsp & (1u << 15);
        t.flipU = tsp & (1u << 18);
        t.flipV = tsp & (1u << 17);
        t.bilinear = ((tsp >> 13) & 3) != 0;
        return t;
    }
    // A mipmapped texture's smaller level (from 0, its largest), down to 8 x 8
    Texture Smaller(uint32_t tsp, uint32_t tcw, unsigned level) const {
        return MakeTexture((tsp & ~0x38u) | (((tsp >> 3) & 7) - level) << 3, tcw);
    }

    // A texel of its last ones, 4 x 4, 2 x 2 and 1 x 1 (`t` its largest; the levels are one after another from the 1 x 1)
    uint32_t SmallestTexel(const Texture &t, uint32_t tcw, uint32_t width, uint32_t x, uint32_t y) const {
        uint32_t at = 3;
        for (uint32_t size = 1; size < width; size *= 2) {
            at += size * size;
        }
        at += Twiddle(x, y, width, width);
        const uint32_t start = (tcw & 0x1FFFFF) << 3, kept = Kept(t, start, at);
        if (t.format == 5 || t.format == 6) {
            return PaletteEntry(t.paletteBase + kept);
        }
        if (t.format == 3 && width > 1) {
            return FromYuv(static_cast<int>(kept >> 8), static_cast<int>(Kept(t, start, at & ~2u) & 0xFF), static_cast<int>(Kept(t, start, at | 2) & 0xFF));
        }
        return Convert(t.format == 3 ? 1 : t.format, static_cast<uint16_t>(kept), 0, x);
    }

    // The wide picture (Pvr::wide): every triangle moved `side` to the right, and those a shift covers stretched by its
    // scale about the board's middle (x 320) and moved by its dx too. Nothing when the view is the board's (or pillarboxed)
    // (`over` false: the board's polygons left where they are, the picture starting `side` to the left of 0)
    void Widen(const Pvr::WideView &view, bool over = true) {
        if ((view.side <= 0 && view.squeeze == 1.0f) || view.pillarbox) {
            return;
        }
        const bool squeezed = view.squeeze != 1.0f;
        const float side = over ? static_cast<float>(view.side) : 0.0f;
        for (std::vector<Triangle> &list : lists) {
            size_t s = 0;
            uint32_t last = 0;
            for (Triangle &t : list) {
                // (the lists are in parameter order, but the translucent one may be sorted later: look up each)
                if (t.word < last) {
                    s = 0;
                }
                last = t.word;
                while (s < view.shifts.size() && view.shifts[s].end <= t.word) {
                    s++;
                }
                if (s < view.shifts.size() && view.shifts[s].first <= t.word) {
                    const Pvr::WideShift &shift = view.shifts[s];
                    for (Vertex &v : t.v) {
                        v.x = 320.0f + (v.x - 320.0f) * shift.scale + shift.dx + side;
                    }
                } else if (squeezed) {
                    for (Vertex &v : t.v) {
                        v.x = 320.0f + (v.x - 320.0f) * view.squeeze;
                    }
                } else {
                    for (Vertex &v : t.v) {
                        v.x += side + view.slide;
                    }
                }
            }
        }
        for (std::vector<VolumeTriangle> &list : volumes) {
            for (VolumeTriangle &t : list) {
                for (Vertex &v : t.v) {
                    v.x = squeezed ? 320.0f + (v.x - 320.0f) * view.squeeze : v.x + side + view.slide;
                }
            }
        }
    }

    // (a volume's triangles come one after another; the last one says it is, and how the volume counts)
    void AddVolume(bool translucent, VolumeTriangle t) {
        const uint32_t mode = t.isp >> 29;
        if (m_volumeOver) {
            volumeModes.push_back(0);
        }
        t.volume = static_cast<uint32_t>(volumeModes.size() - 1);
        volumes[translucent].push_back(t);
        m_volumeOver = mode == 1 || mode == 2;
        if (m_volumeOver) {
            volumeModes.back() = mode;
        }
    }

    // The display lists, into triangles by list
    // (for the GPU: the opaque and punch-through triangles that are not drawn, turned away or of no size, left out as they come;
    // and the nearest and the farthest 1/w of all, those too)
    bool seenOnly = false, measure = false;
    float least = std::numeric_limits<float>::max(), most = 0;
    // (for a picture of which only a part is kept: polygons wholly outside `right` x `bottom`, from 0, left out as they come, as
    // BoardRaster would leave them out. Not punch-through ones: a culled one counts there. A sprite's two triangles are one
    // polygon: both or neither. 0: none left out)
    int right = 0, bottom = 0;
    bool Outside(std::initializer_list<const Vertex *> corners) const {
        double lowX = (*corners.begin())->x, highX = lowX, lowY = (*corners.begin())->y, highY = lowY;
        for (const Vertex *v : corners) {
            if (!std::isfinite(v->x) || !std::isfinite(v->y)) {
                return true;
            }
            lowX = std::min<double>(lowX, v->x), highX = std::max<double>(highX, v->x);
            lowY = std::min<double>(lowY, v->y), highY = std::max<double>(highY, v->y);
        }
        return highX < 0 || highY < 0 || lowX >= right || lowY >= bottom;
    }
    // (the same corner by corner: the sides of the part kept it is past, 1 to 8, and 16 for one that is nowhere. A triangle is outside
    // when its three share a side, or one is nowhere)
    unsigned SidesOf(float x, float y) const {
        return (x < 0 ? 1u : 0u) | (y < 0 ? 2u : 0u) | (x >= static_cast<float>(right) ? 4u : 0u) | (y >= static_cast<float>(bottom) ? 8u : 0u) |
               (std::isfinite(x) && std::isfinite(y) ? 0u : 16u);
    }
    // (the passes this render does not draw, found before: the GPU's lists are read on a thread beside the game, which may
    // have written another region array by then. Null: found here)
    const std::vector<Span> *passesLeftOut = nullptr;
    static std::vector<Span> PassesOut(const std::vector<uint32_t> &data, const Pvr &board) {
        return PassesLeftOut(data, board.regs, [&](uint32_t a) { return board.Read32(a); });
    }

    void Parse(const std::vector<uint32_t> &data) {
        NoStrips none;
        Parse(data, none);
    }

    // (who takes the opaque and punch-through polygons as they come, in place of `lists`: port/gpu_render.cpp, whose vertices are
    // then written once for the up to three triangles of a strip they are in. `Strip`: a triangle of this polygon is seen, `More`:
    // another of it; `Corner`: a vertex of it to be made, giving its number (from its words where they are `Plain` to it);
    // `Triangle`: of three such. `Whole`: one by itself, the last of its list for now: a sprite's, one in a single colour, or one
    // reaching far past the picture (`Far`), which is cut)
    struct NoStrips {
        enum : bool { kTakes = false };
    };
    float slide = 0; // (what every x of theirs is moved by: Widen, where it does nothing else)
    template <class Strips> void Parse(const std::vector<uint32_t> &data, Strips &strips) {
        int list = -1;
        uint32_t pcw = 0;
        bool sprite = false, modVolume = false;
        Colour faceBase, faceOffset, lastFace;
        std::vector<Vertex> strip;
        // (the strip's last two corners for `strips`, the older first: their words, and their vertices' numbers once made)
        struct Given {
            const uint32_t *d = nullptr;
            float x = 0, y = 0, z = 0;
            uint32_t made = UINT32_MAX;
        } given[2];
        size_t givenIn = 0;
        bool takes = false;
        uint32_t current = 0, tiles = 0, clipMode = 0, volumeIsp = 0;
        Inside second;
        Colour faceBase2, lastFace2;
        int clip[4] = {0, 0, 63, 63};
        std::map<std::array<int, 5>, uint32_t> clips; // (a clip and its mode: its set)
        std::array<int, 5> clipLast{};
        uint32_t clipSet = 0; // (the last one's; 0: none yet)
        uint32_t within = 0; // (the next triangle's second colours: `insides`)
        // (made in its place in the list: a copy of one just written waits on the writes)
        auto put = [&](int to, const Vertex &a, const Vertex &b, const Vertex &c, uint32_t at) {
            Triangle &t = lists[to].emplace_back();
            t.v[0] = a, t.v[1] = b, t.v[2] = c;
            t.params = current;
            t.word = at;
            t.tiles = tiles;
            t.shadow = pcw & (1u << 7);
            t.inside = within;
        };
        auto add = [&](int to, const Vertex &a, const Vertex &b, const Vertex &c, uint32_t at) {
            if (measure) {
                for (const float z : {a.z, b.z, c.z}) {
                    if (z > 0 && z <= std::numeric_limits<float>::max()) {
                        least = std::min(least, z), most = std::max(most, z);
                    }
                }
                const double area = AreaOf(a, b, c);
                const unsigned cull = (params[current].isp >> 27) & 3;
                if (seenOnly && to != 2 && (area == 0 || !std::isfinite(area) || (cull == 2 && area < 0) || (cull == 3 && area > 0))) {
                    return false;
                }
            }
            if (right && to != 4 && !sprite && Outside({&a, &b, &c})) {
                return false;
            }
            if constexpr (Strips::kTakes) {
                if (to == 0 || to == 4) {
                    put(to, a, b, c, at);
                    for (Vertex &v : lists[to].back().v) {
                        v.x += slide;
                    }
                    strips.Whole(*this, to);
                    lists[to].pop_back();
                    return true;
                }
            }
            put(to, a, b, c, at);
            return true;
        };
        // A polygon's vertex as its parameters `d` give it (the header's colours and words are the strip's)
        auto vertexAt = [&](const uint32_t *d) {
            const bool texture = pcw & (1u << 3), volume = pcw & (1u << 6), uv16 = pcw & 1;
            const unsigned colour = (pcw >> 4) & 3;
            Vertex v;
            v.x = F(d[1]), v.y = F(d[2]), v.z = F(d[3]);
            auto intensity = [&](float base, float offset) {
                v.base = {faceBase.a, faceBase.r * base, faceBase.g * base, faceBase.b * base};
                v.offset = {faceOffset.a, faceOffset.r * offset, faceOffset.g * offset, faceOffset.b * offset};
            };
            if (!texture) {
                if (volume) {
                    if (colour == 0) {
                        v.base = Unpack(d[4]);
                    } else {
                        intensity(F(d[4]), 0);
                    }
                } else if (colour == 0) {
                    v.base = Unpack(d[6]);
                } else if (colour == 1) {
                    v.base = {F(d[4]), F(d[5]), F(d[6]), F(d[7])};
                } else {
                    intensity(F(d[6]), 0);
                }
            } else {
                if (uv16) {
                    v.u = F(d[4] & 0xFFFF0000u);
                    v.v = F(d[4] << 16);
                } else {
                    v.u = F(d[4]);
                    v.v = F(d[5]);
                }
                if (colour == 0) {
                    v.base = Unpack(d[6]);
                    v.offset = Unpack(d[7]);
                } else if (colour == 1 && !volume) {
                    v.base = {F(d[8]), F(d[9]), F(d[10]), F(d[11])};
                    v.offset = {F(d[12]), F(d[13]), F(d[14]), F(d[15])};
                } else {
                    intensity(F(d[6]), F(d[7]));
                }
            }
            if (!(params[current].tsp & (1u << 20))) {
                v.base.a = 1;
            }
            return v;
        };
        // (where only a part of the picture is kept, most triangles are outside it: known by where their corners are, and only
        // the vertices of the others are read out. The strip's last three; a volume's second colours are read as they come)
        struct Corner {
            const uint32_t *d = nullptr;
            unsigned sides = 0;
            bool read = false;
            Vertex v;
        } corners[3];
        size_t cornersIn = 0; // (of this strip)
        // (the passes this render's region array does not point at: machine/ta_passes.h)
        const std::vector<Span> leftOut = passesLeftOut ? *passesLeftOut : PassesOut(data, pvr);
        size_t nextOut = 0;
        for (size_t at = 0; at + 8 <= data.size();) {
            if (nextOut < leftOut.size() && at >= leftOut[nextOut].first) {
                at = leftOut[nextOut++].end;
                list = -1;
                strip.clear(), cornersIn = givenIn = 0;
                continue;
            }
            const uint32_t *d = &data[at];
            const unsigned type = d[0] >> 29;
            unsigned words = 8;
            if (type == 0) {
                list = -1;
                strip.clear(), cornersIn = givenIn = 0;
            } else if (type == 1) { // (the user clip, in tiles)
                clip[0] = d[4] & 63, clip[1] = d[5] & 15, clip[2] = d[6] & 63, clip[3] = d[7] & 15;
            } else if (type == 4 || type == 5) {
                if (list < 0) {
                    list = static_cast<int>((d[0] >> 24) & 7);
                    if (list > 4) {
                        list = 0;
                    }
                }
                pcw = d[0];
                sprite = type == 5;
                modVolume = list == 1 || list == 3;
                strip.clear(), cornersIn = givenIn = 0;
                // (its clip: 2 drawn inside it, 3 outside. The group bits' own enable bit says whether this one sets it)
                if (pcw & (1u << 23)) {
                    clipMode = (pcw >> 16) & 3;
                }
                tiles = 0;
                if (clipMode >= 2) {
                    const std::array<int, 5> key{clip[0], clip[1], clip[2], clip[3], static_cast<int>(clipMode)};
                    if (key != clipLast || !clipSet) {
                    const auto [it, fresh] = clips.try_emplace(key, static_cast<uint32_t>(tileSets.size()));
                    clipLast = key, clipSet = it->second;
                    if (fresh) {
                        TileSet set;
                        const int lastColumn = static_cast<int>(pvr.regs[kGlobTileClip >> 2] & 0x3F);
                        set.last = lastColumn;
                        set.left = clip[0] == 0 && clip[2] >= lastColumn;
                        set.right = set.left;
                        if (clipMode == 3) {
                            set.left = clip[0] > 0, set.right = clip[2] < lastColumn;
                        }
                        for (int y = 0; y < 64; y++) {
                            for (int x = 0; x < 64; x++) {
                                const bool inside = x >= clip[0] && x <= clip[2] && y >= clip[1] && y <= clip[3];
                                set.in[static_cast<size_t>(y) * 64 + static_cast<size_t>(x)] = inside == (clipMode == 2);
                            }
                        }
                        std::copy(clip, clip + 4, set.clip);
                        set.mode = static_cast<int>(clipMode);
                        tileSets.push_back(set);
                    }
                    }
                    tiles = clipSet;
                }
                if (modVolume) {
                    volumeIsp = d[1];
                } else {
                    Params p;
                    p.isp = d[1];
                    p.tsp = d[2];
                    p.tcw = d[3];
                    p.texture = pcw & (1u << 3);
                    p.offset = p.texture && (pcw & (1u << 2));
                    p.gouraud = pcw & (1u << 1);
                    if (p.texture) {
                        p.tex = MakeTexture(p.tsp, p.tcw);
                    }
                    const bool useAlpha = p.tsp & (1u << 20);
                    const unsigned colour = (pcw >> 4) & 3;
                    const bool volume = pcw & (1u << 6);
                    if (volume && !sprite) {
                        second.tsp = d[4], second.tcw = d[5];
                    }
                    if (sprite) {
                        faceBase = Unpack(d[4]);
                        faceOffset = p.offset ? Unpack(d[5]) : Colour{};
                    } else if (colour == 2) {
                        if (p.offset || volume) {
                            words = 16;
                            if (at + 16 > data.size()) {
                                break;
                            }
                            faceBase = {F(d[8]), F(d[9]), F(d[10]), F(d[11])};
                            faceOffset = {F(d[12]), F(d[13]), F(d[14]), F(d[15])};
                            if (volume) {
                                faceBase2 = lastFace2 = faceOffset;
                                faceOffset = {};
                            }
                        } else {
                            faceBase = {F(d[4]), F(d[5]), F(d[6]), F(d[7])};
                            faceOffset = {};
                        }
                        lastFace = faceBase;
                    } else if (colour == 3) {
                        faceBase = lastFace, faceBase2 = lastFace2;
                        faceOffset = {};
                    }
                    if (!useAlpha) {
                        faceBase.a = 1;
                    }
                    current = static_cast<uint32_t>(params.size());
                    params.push_back(p);
                    if constexpr (Strips::kTakes) {
                        // (one colour for its whole triangle, or a volume's second ones: each by itself)
                        takes = (list == 0 || list == 4) && !sprite && !volume && p.gouraud;
                    }
                }
            } else if (type == 7 && list >= 0) {
                const bool texture = pcw & (1u << 3), volume = pcw & (1u << 6), uv16 = pcw & 1;
                const unsigned colour = (pcw >> 4) & 3;
                const bool wide = modVolume || sprite || (texture && (colour == 1 || volume));
                if (wide) {
                    words = 16;
                    if (at + 16 > data.size()) {
                        break;
                    }
                }
                if (modVolume) {
                    VolumeTriangle t;
                    for (int i = 0; i < 3; i++) {
                        t.v[i].x = F(d[1 + 3 * i]), t.v[i].y = F(d[2 + 3 * i]), t.v[i].z = F(d[3 + 3 * i]);
                    }
                    t.isp = volumeIsp, t.tiles = tiles;
                    AddVolume(list == 3, t);
                } else if (sprite) {
                    Vertex q[4];
                    q[0].x = F(d[1]), q[0].y = F(d[2]), q[0].z = F(d[3]);
                    q[1].x = F(d[4]), q[1].y = F(d[5]), q[1].z = F(d[6]);
                    q[2].x = F(d[7]), q[2].y = F(d[8]), q[2].z = F(d[9]);
                    q[3].x = F(d[10]), q[3].y = F(d[11]), q[3].z = q[0].z + q[2].z - q[1].z;
                    if (texture) {
                        auto uv = [&](Vertex &v, uint32_t w) {
                            v.u = F(w & 0xFFFF0000u);
                            v.v = F(w << 16);
                        };
                        uv(q[0], d[13]);
                        uv(q[1], d[14]);
                        uv(q[2], d[15]);
                        q[3].u = q[0].u + q[2].u - q[1].u;
                        q[3].v = q[0].v + q[2].v - q[1].v;
                    }
                    for (Vertex &v : q) {
                        v.base = faceBase;
                        v.offset = faceOffset;
                    }
                    if (!right || list == 4 || !Outside({&q[0], &q[1], &q[2], &q[3]})) {
                        add(list, q[0], q[1], q[2], static_cast<uint32_t>(at));
                        add(list, q[0], q[2], q[3], static_cast<uint32_t>(at));
                    }
                } else if (Strips::kTakes && takes) {
                    if constexpr (Strips::kTakes) {
                        // (as the general way below, for all its vertices that come together; only what its corners' places say is
                        // looked at until a triangle is known to be seen)
                        const size_t stop = nextOut < leftOut.size() ? std::min(data.size(), leftOut[nextOut].first) : data.size();
                        const unsigned cull = (params[current].isp >> 27) & 3;
                        const bool plain = strips.Plain(pcw);
                        float low = least, high = most;
                        const auto seen = [&](float z) {
                            if (z > 0 && z <= std::numeric_limits<float>::max()) {
                                low = std::min(low, z), high = std::max(high, z);
                            }
                        };
                        bool begun = false;
                        Given before = given[0], last = given[1];
                        for (;;) {
                            d = &data[at];
                            Given c{d, F(d[1]) + slide, F(d[2]), F(d[3]), UINT32_MAX};
                            if (const size_t n = ++givenIn; n >= 3) {
                                if (n == 3) {
                                    seen(before.z), seen(last.z);
                                }
                                seen(c.z);
                                // (each vertex with the two before it, every other one turned round)
                                Given &a = n % 2 ? before : last, &b = n % 2 ? last : before;
                                const double x = a.x, y = a.y;
                                const double area = (b.x - x) * (c.y - y) - (c.x - x) * (b.y - y);
                                if (area != 0 && std::isfinite(area) && !(cull == 2 && area < 0) && !(cull == 3 && area > 0)) {
                                    if (Strips::Far(a.x, a.y) || Strips::Far(b.x, b.y) || Strips::Far(c.x, c.y)) [[unlikely]] {
                                        put(list, vertexAt(a.d), vertexAt(b.d), vertexAt(c.d), static_cast<uint32_t>(at));
                                        for (Vertex &v : lists[list].back().v) {
                                            v.x += slide;
                                        }
                                        strips.Whole(*this, list);
                                        lists[list].pop_back();
                                        begun = false;
                                        // (no corner made before this one is used after it: the far one is in the strip's next two as well)
                                    } else {
                                        if (!begun) {
                                            strips.Strip(*this, list, current, tiles, pcw & (1u << 7));
                                            begun = true;
                                        } else {
                                            strips.More();
                                        }
                                        for (Given *one : {&a, &b, &c}) {
                                            if (one->made == UINT32_MAX) {
                                                one->made = plain ? strips.Corner(one->d, one->x, pcw) : strips.Corner(vertexAt(one->d), one->x);
                                            }
                                        }
                                        strips.Triangle(a.made, b.made, c.made);
                                    }
                                }
                            }
                            before = last, last = c;
                            if (d[0] & (1u << 28)) {
                                givenIn = 0; // (end of strip)
                            }
                            if (at + 2 * words > stop || data[at + words] >> 29 != 7) {
                                break;
                            }
                            at += words;
                        }
                        given[0] = before, given[1] = last;
                        least = low, most = high;
                    }
                } else if (right && list != 4 && !volume && !measure) {
                    Corner &c = corners[cornersIn % 3];
                    c.d = d, c.sides = SidesOf(F(d[1]), F(d[2])), c.read = false;
                    if (const size_t n = ++cornersIn; n >= 3) {
                        // (a strip: each vertex with the two before it, every other one turned round)
                        const size_t odd = n % 2;
                        Corner *const three[3] = {&corners[(n - 2 - odd) % 3], &corners[(n - 3 + odd) % 3], &c};
                        const unsigned any = corners[0].sides | corners[1].sides | corners[2].sides, all = corners[0].sides & corners[1].sides & corners[2].sides;
                        if (!(any & 16) && !all) {
                            for (Corner *one : three) {
                                if (!one->read) {
                                    one->v = vertexAt(one->d), one->read = true;
                                }
                            }
                            put(list, three[0]->v, three[1]->v, three[2]->v, static_cast<uint32_t>(at));
                        }
                    }
                    if (d[0] & (1u << 28)) {
                        cornersIn = 0; // (end of strip)
                    }
                } else {
                    const Vertex v = vertexAt(d);
                    strip.push_back(v);
                    if (volume) {
                        Vertex &w = second.v[2];
                        w = v;
                        if (!texture) {
                            w.base = colour == 0 ? Unpack(d[5]) : Colour{faceBase2.a, faceBase2.r * F(d[5]), faceBase2.g * F(d[5]), faceBase2.b * F(d[5])};
                        } else {
                            w.u = uv16 ? F(d[8] & 0xFFFF0000u) : F(d[8]), w.v = uv16 ? F(d[8] << 16) : F(d[9]);
                            w.base = colour == 0 ? Unpack(d[10]) : Colour{faceBase2.a, faceBase2.r * F(d[10]), faceBase2.g * F(d[10]), faceBase2.b * F(d[10])};
                            w.offset = colour == 0 ? Unpack(d[11]) : Colour{};
                        }
                        if (strip.size() >= 3) {
                            insides.push_back(second);
                            if (strip.size() % 2 == 0) {
                                std::swap(insides.back().v[0], insides.back().v[1]);
                            }
                        }
                        second.v[0] = second.v[1], second.v[1] = w;
                    }
                    if (strip.size() >= 3) {
                        const size_t n = strip.size();
                        // (a strip: each vertex with the two before it, every other one turned round)
                        const size_t odd = n % 2;
                        within = volume ? static_cast<uint32_t>(insides.size() - 1) : 0;
                        add(list, strip[n - 2 - odd], strip[n - 3 + odd], strip[n - 1], static_cast<uint32_t>(at));
                        within = 0;
                    }
                    if (d[0] & (1u << 28)) {
                        strip.clear(); // (end of strip)
                    }
                }
            }
            at += words;
        }
    }

private:
    bool m_volumeOver = true;
};

} // namespace naomicomp::ta
