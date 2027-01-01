// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// The picture of Sega's Model 2: the geometry processor, which goes through the display list in the buffer RAM once a frame, the
// sort and the drawing of its polygons, and the four tile maps of System 24's chip over and under them.
//
// How each part works is from MAME's model2_v.cpp, model2rd.ipp and segaic24.cpp (BSD-3-Clause, copyright R. Belmont, Olivier
// Galibert, ElSemi, Angelo Salese and Matthew Daniels: THIRD_PARTY_NOTICES.md), and parts of the sums are theirs.
#pragma once
#include "sharp_list.h"

#include <chrono>
#include <cstdint>
#include <memory>
#include <vector>

namespace mare {
class Archive;
}

namespace mare::model2 {

struct Roms;

class Video {
public:
    static constexpr int kWidth = 496, kHeight = 384;

    Video();
    ~Video();

    void Attach(const Roms &roms);
    void Reset();
    // The display list from byte `start` of the buffer RAM on becomes this frame's polygons
    void Parse(const uint32_t *buffer, uint32_t start);
    // A frame is over: the lists of the two before it go a place back. With `another` false its own list is that of the one before
    void Hold(bool another);
    static constexpr int kHeld = 2;
    // The polygons of the list `back` frames ago (0 to kHeld), for the next Draw of it: made now, of the textures and colours as they are
    void DrawSolid(int back);
    // The whole picture, 00BBGGRR, the polygons of the list `back` frames ago
    void Draw(uint32_t *picture, int back);
    void Serialize(Archive &ar);
    void SerializeHeld(Archive &ar); // (the lists before the last)
    void HoldNone();                 // (they are not known: the last one in their place)

    // The same picture with `scale` times the pixels across and down (Internal resolution; 1: none), made with each Draw from the same
    // polygons at the same moment, beside the board's own: that one, and all that is timed, saved or sent, stays as it is. The tile maps
    // are the board's, each pixel larger. None in the test mode, whose picture is not made of polygons
    void SetSharp(int scale, bool onCard = false);
    const SharpList *CardList() const;
    int Sharp() const;
    uint64_t SharpNs() const { return m_sharpNs; } // (the time they took, the waits for the threads in it)
    std::vector<uint32_t> &SharpPicture(); // (may be swapped for another: each Draw makes it whole)
    // How many threads draw the polygons, the one that calls Draw among them. The pictures are the same with any number
    void SetThreads(int threads);

    // --- memory the main processor writes ---
    std::vector<uint16_t> tiles = std::vector<uint16_t>(0x8000);       // 01000000
    std::vector<uint16_t> characters = std::vector<uint16_t>(0x40000); // 01080000
    std::vector<uint16_t> palette = std::vector<uint16_t>(0x2000);     // 01800000
    std::vector<uint16_t> translation = std::vector<uint16_t>(0x6000); // 01810000: for each colour level, what each light makes of it
    std::vector<uint32_t> textures[2] = {std::vector<uint32_t>(0x40000), std::vector<uint32_t>(0x40000)}; // 12000000, 12400000
    bool texturesWritten = true; // (since they were last taken apart: set with each write)
    std::vector<uint8_t> luma = std::vector<uint8_t>(0x8000);          // 12800000
    std::vector<uint16_t> frames[2] = {std::vector<uint16_t>(0x40000), std::vector<uint16_t>(0x40000)};   // 11600000, 11680000
    int xOffset = 84, yOffset = 130;
    uint32_t zClip = 0xFF;
    bool testMode = false; // the frame buffers in place of the polygons
    int shownFrame = 0;

    uint32_t PolygonCount() const { return static_cast<uint32_t>(m_polygons.size()); }

private:
    friend struct SharpFixture;
    struct Point { float x, y, z, u, v; };
    struct Plane { float x, y, z; };
    struct Polygon {
        Point points[10];
        int count;
        int32_t next; // (the one before it at the same depth)
        uint16_t header[4];
        uint16_t depth;
        uint8_t luma, window;
        int32_t detail;
        int16_t viewport[4], center[2];
    };
    struct Look; // (how a polygon is drawn)

    void Push(uint32_t value);
    template <int N> void AddPolygon(uint32_t attributes);
    void SetWindow();
    void ParseObject(const uint32_t *in, const uint32_t *end, uint32_t count);
    uint16_t Depth(float z) const;
    static int Clip(const Point *in, int count, Point *out, const Plane &plane);

    struct Larger; // (the larger picture)
    struct Hands;  // (the threads)
    struct Target { // where polygons are drawn: the board's pixels, or the larger picture's rows that are one thread's
        uint32_t *out;
        int scale = 1, thread = 0, threads = 1;
        SharpList *list = nullptr;
        int32_t finer = 0; // how much smaller a pixel is, in 128ths of a size of texture
    };
    std::unique_ptr<Larger> m_larger;
    uint64_t m_sharpNs = 0;
    std::unique_ptr<Hands> m_hands;
    std::vector<uint16_t> OnShow(); // the depths there are polygons at, the nearest first, and m_heads of them
    void DrawLists(uint32_t *picture, int back);
    void DrawPolygons(const Target &to, const std::vector<uint16_t> &depths) const;
    void DrawPolygon(const Polygon &p, const Target &to) const;
    // The sheets with a byte to a texel, 2048 across and 1024 down, and the words that is of: what differs is taken apart again before a list is drawn
    void TakeTexturesApart();
    bool m_everApart = false;
    static constexpr uint32_t kSheetWidth = 2048, kSheetHeight = 1024;
    std::vector<uint32_t> m_apartOf[2] = {std::vector<uint32_t>(0x40000), std::vector<uint32_t>(0x40000)};
    std::vector<uint8_t> m_texels[2] = {std::vector<uint8_t>(kSheetWidth * kSheetHeight), std::vector<uint8_t>(kSheetWidth * kSheetHeight)};
    template <bool kTexture, bool kHoles> void Fill(const Look &look, const Point *v, int count) const;
    template <bool kTexture, bool kHoles> void Span(const Look &look, int y, int x0, int x1, float z, float u, float w, float dz, float du, float dw) const;
    template <bool kHoles> static uint32_t Texel(const Look &look, int level, int32_t u, int32_t v);
    void DrawTiles(uint32_t *picture, int layer, bool front, bool opaque);
    void DrawLine(uint32_t *out, int map, int y, int x0, int x1, uint32_t scrollX, uint32_t line, const uint16_t *mask, bool inside, bool front, bool opaque);
    uint32_t Colour(uint32_t r, uint32_t g, uint32_t b) const { return static_cast<uint32_t>(m_gamma[b & 0xFF]) << 16 | static_cast<uint32_t>(m_gamma[g & 0xFF]) << 8 | m_gamma[r & 0xFF]; }

    // --- the geometry processor's own ---
    struct Material { float diffuse, ambient, shine; uint32_t shineKind; };
    struct {
        uint32_t mode = 0;
        float matrix[12] = {};
        float focusX = 0, focusY = 0, lightX = 0, lightY = 0, lightZ = 0, detail = 0;
        Material materials[32] = {};
        float distance[32] = {};
        uint32_t slow[0x8000] = {}, fast[0x8000] = {}; // its two RAMs
    } m_geo;
    const uint32_t *m_polygonRom = nullptr;
    uint32_t m_polygonMask = 0;
    const uint16_t *m_textureRom = nullptr;
    uint32_t m_textureMask = 0;

    // --- the sort's ---
    struct {
        uint32_t words[32] = {};
        uint32_t count = 0, command = 0;
        float lastDepth = 0;
        uint32_t adjust = 0;
        uint32_t eye = 0, window = 0;
        int16_t viewport[4] = {}, center[4][2] = {};
        Plane planes[4][4] = {};
        uint16_t points[0x10000] = {}; // (texture coordinates and headers)
        uint16_t logs[0x8000] = {};
    } m_sort;
    std::vector<Polygon> m_polygons;
    std::vector<int32_t> m_first = std::vector<int32_t>(0x10000, -1); // the last polygon at each depth
    uint64_t m_lists = 1, m_list = 1; // (each list has its own number, and this one's)
    struct List {
        std::vector<Polygon> polygons;
        uint32_t windows = 0; // (the last one's number)
        uint64_t number = 0;
    } m_held[kHeld]; // the one of the frame before, and before that
    const std::vector<Polygon> *m_shown = &m_polygons; // the list being drawn, its windows, and the last polygon at each of its depths
    uint32_t m_shownWindows = 0;
    std::vector<int32_t> m_heads = std::vector<int32_t>(0x10000, -1);
    uint64_t m_solidOf = 0; // (the list in m_solid; 0: none)
    std::vector<uint32_t> m_solid = std::vector<uint32_t>(kWidth * kHeight);
    uint8_t m_gamma[256] = {};
    uint32_t m_pens[0x1000] = {};
};

} // namespace mare::model2
