// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The picture as the PowerVR2 works it out, at the board's own size: tile by tile, hidden surfaces first, the
// translucent polygons sorted at each pixel, and each pixel's colour in the chip's whole numbers (the texture's filter in
// 32nds, 255 counting as 256 in a blend, each product cut to 8 bits by itself, the frame buffer's dither). The rules are
// those skmp's console tests found (docs/PICTURE.md, THIRD_PARTY_NOTICES.md).
#pragma once

#include "ta_scene.h"

#include <functional>
#include <array>
#include <cfenv>
#include <condition_variable>
#include <deque>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

// (GCC alone makes a whole call tree again for another processor: the Linux and Windows builds)
#if defined(__x86_64__) && defined(__GNUC__) && !defined(__clang__)
#define NAOMICOMP_WIDE_VECTORS 1
#else
#define NAOMICOMP_WIDE_VECTORS 0
#endif

namespace naomicomp {

class BoardRaster {
public:
    // Off: colours in floating point and blended to the nearest 1/255, as a GPU does it (to compare)
    bool whole = true;
    int width = 0, height = 0;
    // 0xAARRGGBB, before the frame buffer's format takes bits off
    std::vector<uint32_t> colour;
    // The scene's tiles, `side` columns more on each side (widescreen: the board's own columns stay as they are).
    // On `threads` threads besides this one; the same whatever their number
    void Draw(const ta::Scene &scene, int tilesX, int tilesY, int side = 0) {
        Start(scene, tilesX, tilesY, side);
        Finish();
    }
    // The same in two halves: Start reads out all there is to know (the polygons, their textures, the registers), so video
    // memory and the registers may change after it; the threads draw while the caller goes on. The scene itself stays
    // until Finish, which helps with the tiles left and waits for the last. `after`: done once all the tiles are, by
    // whichever thread did the last one
    void Start(const ta::Scene &scene, int tilesX, int tilesY, int side = 0, std::function<void()> after = {});
    void Finish();
    // (as many as there are processors for beside the game's, the sound's and the window's; the process may have fewer than
    // the machine: taskset)
    unsigned threads = Spare();
    static unsigned Spare();
    // The background plane drawn as this one colour (0xAARRGGBB), at its own depth, in place of its own colour or
    // texture (the scene export, port/scene_take.h: a part of the picture drawn alone over black and over white)
    bool plainBackground = false;
    uint32_t plainColour = 0xFF000000u;
    // Parts of the scene Start was given last (the same one still, unchanged), without working its polygons out again: only
    // the triangles of `list` (0, 2 or 4; -1: none) that `part` says yes to, by their place in it, drawn. Over the
    // scene's own background, or with `plain` over `first` in `colour` and over `second` in `other`, both at once (what
    // covers a pixel, and with what colour, is the same over any background). `keepParts` set before that Start
    bool keepParts = false;
    // The whole picture's tiles, where Start is told to draw fewer of them (0: all are drawn)
    int wholeColumns = 0, wholeRows = 0;
    void DrawPart(const ta::Scene &scene, int list, const std::function<bool(size_t)> &part, bool plain, uint32_t first = 0, uint32_t second = 0);
    std::vector<uint32_t> other;
    // Set before that Start as well: which of the opaque list's triangles are not in the part of it wanted over black and
    // white (1). Where a tile has none of those, that part is what Start's drawing has once its opaque polygons are done,
    // so it is taken there, and DrawKept draws only the tiles left
    const std::vector<uint8_t> *opaqueOut = nullptr;
    void DrawKept(const ta::Scene &scene);
    // Called between tiles and between pieces of the set-up, by whichever thread is at them: work of no hurry waits in it
    std::function<void()> pause;
    size_t Polygons() const {
        return m_polygons;
    }
    BoardRaster() = default;
    ~BoardRaster();
    BoardRaster(const BoardRaster &) = delete;
    BoardRaster &operator=(const BoardRaster &) = delete;
    // What the tiles go through on their way to the frame buffer (SCALER_CTL, Y_COEFF): the vertical filter over three
    // lines, the vertical scale, half the width. `colour`, `width` and `height` become the picture written
    void Scale(uint32_t scalerCtl, uint32_t yCoeff);
    // A colour as FB_W_CTRL's format keeps it (dithered when it says so), widened again to 8 bits a channel
    static uint32_t Stored(uint32_t argb, int x, int y, uint32_t fbWCtrl, bool whole);
    // The same as the bits the format puts in video memory (the 24 and 32-bit ones: the colour itself)
    static uint32_t Packed(uint32_t argb, int x, int y, uint32_t fbWCtrl);

private:
    // value = a x + b y + c, each coefficient 16 bits as the chip keeps it
    struct Plane {
        double a = 0, b = 0, c = 0;
        double At(double x, double y) const {
            return a * x + b * y + c;
        }
    };
    // A texture read out: its colours, or its numbers into the palette
    struct Decoded {
        std::vector<uint32_t> colours;
        std::vector<uint16_t> numbers;
        uint64_t pages = 0, lastUsed = 0;
    };
    // A polygon, in two parts: what its place in the picture takes, and what its colours do. Of a mirror's 31,000 polygons two in
    // three face away and one in eight is ever seen, so the second is made by the first tile that shades it (Ink)
    struct Place {
        const ta::Params *params = nullptr;
        const Decoded *const *texels = nullptr; // (its levels, the largest first)
        uint32_t strideMask = 0xFFFFFFFFu;      // (what filtering keeps of a texel: a strided texture's is widened by zeros)
        uint32_t inside = 0;                    // (what it is in a modifier volume: m_inside, from 1)
        bool culled = false;                    // (facing away or too small)
        unsigned corners = 3;
        uint32_t order = 0; // (among all the polygons: the later one is in front at the same depth)
        // An edge from a corner to the next, in the chip's 24 bits: across is a's x less b's, down its y, through b.x a.y - a.x b.y
        struct Edge {
            double across, down, through;
        } edge[4];
        bool turned = false;  // (inside is where the edges are below zero)
        int x0, x1, y0, y1;   // (the tiles it is in)
        int rowFirst, rowLast; // (the lines it is drawn on)
        // The depth's plane before it is divided by the determinant, and one over that; with no determinant the mean
        double za = 0, zb = 0, zc = 0, zInverse = 0;
        // What the colours are made from: the scene's, which outlives the drawing
        const ta::Triangle *from = nullptr;
        const ta::Vertex *fourth = nullptr;
        bool dark = false; // (in a volume: its colours by the shadow's scale)
    };
    struct Corners;
    struct Colours {
        double levelScale = 0;                  // (what one over 1/w squared is multiplied by for the mipmap level; 0: one level)
        bool lastLevel = false;                 // (no area at all: the smallest level)
        unsigned flatChannels = 0, flatOffsets = 0; // (the channels with one value at every pixel: A, R, G, B)
        bool flatColour = false;                // (the same colour all over)
        Plane depth; // (1/w to a double's precision, for the picture as a GPU makes it)
        Plane w, u, v, base[4], offset[4];
        uint32_t flatBase = 0, flatOffset = 0;
    };
    struct Prim : Place, Colours {
        enum : uint8_t { kNone, kBegun, kMade };
        uint8_t ink = kNone; // (whether its Colours are there: read and set as an atomic while tiles are drawn)
    };
    // A polygon in one tile, as the chip steps through it: each edge a start and two steps in whole units
    struct Cover {
        struct Edge {
            int64_t start, right, down, zero;
        } edge[4];
        unsigned edges = 0;
        int y0 = 0, y1 = 0;
        // Its depth at a pixel: start + 2 x right + 2 y down, times `unit`
        int64_t depth = 0, right = 0, down = 0;
        double unit = 0, below = 0; // (below zero: whole steps of 2^negative units, each `below`)
        int negative = 0;
        bool flat = false; // (one depth all over the tile: `value`)
        float value = 0;
        float Depth(int x, int y) const;
        void Depths(int x, int y, int count, float *out) const;
        bool Line(int y, int &from, int &to) const;
    };
    bool Start(const Prim &p, int left, int top, Cover &out) const;
    static float Steps(const Cover &c, int64_t t);
    // A plane along a run of pixels on one line of a tile: whole units of the tile's grid (2^unit), stepped
    struct Run {
        int32_t start = 0, step = 0, unit = 0;
    };
    struct Runs {
        Run w, u, v, base[4], offset[4];
    };
    struct InTile {
        double across, down;
        int32_t step, start, unit;
    };
    struct Planes {
        const Prim *p = nullptr;
        InTile w, u, v, base[4], offset[4];
    };
    static void Ready(const Plane &p, int tileLeft, int tileTop, InTile &out);
    void Begin(const Prim &p, Planes &planes, int left, int top, int x, int y, Runs &out) const;
    static Run Begin(const Plane &p, int tileLeft, int tileTop, double x, double y, int point);
    void Begin(const Prim &p, int left, int top, int x, int y, Runs &out, int point = -1) const;
    // `outside`: a polygon wholly outside what is drawn, which its caller leaves out: worked out all the same, or given up
    // (false) as soon as that is known, or once it is known whether it is culled too
    enum class Outside { Worked, Left, LeftOnceCulled };
    bool WhollyOutside(const ta::Triangle &t, const ta::Vertex *fourth, int columns, int rows) const; // (by its corners alone, as Setup's x0 to y1 are empty)
    // Its Place. False: not drawn, and then only a punch-through one's `culled` and its tiles are kept (LeftOnceCulled)
    bool Setup(const ta::Triangle &t, const ta::Vertex *fourth, const ta::Params &p, Prim &out, Outside outside = Outside::Worked) const;
    // Its Colours, from its Place and its corners
    void Paint(const ta::Triangle &t, const ta::Vertex *fourth, Prim &out) const;
    // A primitive with its Colours, made now if no tile has shaded it yet
    const Prim &Inked(const Prim &p) const {
        if (__atomic_load_n(&p.ink, __ATOMIC_ACQUIRE) != Prim::kMade) [[unlikely]] {
            MakeInk(const_cast<Prim &>(p));
        }
        return p;
    }
    void MakeInk(Prim &p) const;
    std::fenv_t m_rounding{};   // (the game's thread's at Start: every sum rounds as it has them, on whatever thread)
    uint32_t m_shadowScale = 0; // (the darker colours')
    // The first `count` pixels of a run (a tile's line at most), their colours before the blend
    void Shade(const Prim &p, const Runs &runs, int count, uint32_t *out, bool fine = false) const;
    uint32_t ShadeFloat(const ta::Scene &scene, const Prim &p, double x, double y) const;
    uint32_t Blend(uint32_t src, uint32_t dst, uint32_t tsp) const;
    void Blend(const uint32_t *src, uint32_t *dst, int count, uint32_t tsp) const;
    struct Work; // (what a thread needs for a tile)
    // A tile as the region array has it: its place, what it says, and its polygons (m_bins)
    struct Region {
        int column, row;
        uint32_t control, has;
        size_t bin;
    };
    void Regions(const ta::Scene &scene);
    void Chain(const ta::Scene &scene, size_t first, size_t last, Work &work);
#if NAOMICOMP_WIDE_VECTORS
    void ChainWide(const ta::Scene &scene, size_t first, size_t last, Work &work);
#endif
    bool Tile(const ta::Scene &scene, const Region &region, Work &work);
    void Tiles(Work &work);
    // Pieces of work done by this thread and the raster's together, between two drawings (each once, in any order)
    void Together(int pieces, const std::function<void(int)> &piece);
    void Pieces();
    void StartThreads();
    static constexpr int kPiece = 64; // (the primitives in one)
    // What is wanted of a primitive to put it in the tiles, by itself: the whole of it (m_prims) stays where a thread made it
    struct Spot {
        int x0, x1, y0, y1;
        bool placed = false, reads = false, dark = false; // (left out if not placed; has a texture; has its colours in a volume)
    };
    std::vector<Spot> m_spots;
    size_t m_polygons = 0; // (those in the tiles)
    struct Levels {
        const Decoded *level[11] = {};
    };
    const Decoded *Read(const ta::Scene &scene, const ta::Texture &t, uint32_t start, int level);
    std::vector<Levels> m_levels; // (by the scene's parameters)
    std::unordered_map<uint64_t, std::unique_ptr<Decoded>> m_textures;
    uint32_t m_palette[1024];
    uint64_t m_frame = 0;
    std::vector<Prim> m_prims[5]; // (0, 2 and 4: a place for each of the scene's, made or not, never made fewer)
    std::vector<std::vector<uint32_t>> m_bins[5]; // (per tile, the primitives that may touch it, in order)
    std::vector<Region> m_regions;
    std::vector<size_t> m_chains;  // (the first of each that go on from one another, and the end)
    std::vector<size_t> m_writer;  // (a tile: the last of those to write it out)
    int m_lastColumn = 0;          // (the last tile's)
    std::vector<Prim> m_inside;    // (primitives as they are in a modifier volume)
    std::deque<ta::Params> m_insideParams;
    std::deque<Levels> m_insideLevels;
    Prim m_background, m_otherBackground; // (the second: DrawPart's)
    bool m_twice = false;                 // (over two backgrounds, into `colour` and `other`)
    std::vector<uint32_t> m_from[5];      // (keepParts: each primitive's triangle, and the tiles' primitives, all of them)
    std::vector<std::vector<uint32_t>> m_allBins[5];
    int m_fullWidth = 0, m_fullHeight = 0; // (before Scale)
    void Background(const ta::Scene &scene);
    void Plain(const ta::Scene &scene, uint32_t one); // (the background as DrawPart has it, one colour)
    void DrawBins(const ta::Scene &scene);
    std::vector<uint32_t> m_keptColour, m_keptOther; // (opaqueOut's part, by tile: over black, and over white)
    std::vector<uint8_t> m_kept;                     // (the tiles that have it)
    std::vector<uint8_t> m_whole;                    // (... that could: none of opaqueOut's in them)
    bool m_keeping = false, m_onlyLeft = false;
    Prim m_plain[2];
    ta::Params m_plainParams[2];
    void Go(const ta::Scene &scene, std::function<void()> after);
    void ScaleOne(uint32_t scalerCtl, uint32_t yCoeff);
    float m_backgroundDepth = 0;
    ta::Params m_backgroundParams;
    Levels m_backgroundLevels;
    uint32_t m_cull = 0, m_perpendicular = 0;
    double m_half = 0.5, m_shadeHalf = 0.5; // (a pixel's middle, for its depth and for its colour)
    int m_columns = 0, m_rows = 0, m_firstTile = 0, m_side = 0; // (tiles drawn, the first one's column: below 0 when wide)
    // The threads: each drawing is a number they wait for
    std::vector<std::thread> m_threads;
    std::mutex m_lock;
    std::condition_variable m_start, m_finished;
    const ta::Scene *m_scene = nullptr;
    std::array<uint32_t, 0x2000 / 4> m_regs{}; // (as they were at Start)
    std::function<void()> m_after;
    uint64_t m_drawing = 0;
    int m_next = 0, m_left = 0, m_count = 0; // (the tiles' chains: the next to take, those not done, and all)
    const std::function<void(int)> *m_piece = nullptr; // (Together's)
    int m_pieceNext = 0, m_pieceLeft = 0, m_pieces = 0;
    bool m_stop = false, m_forget = false;
};

} // namespace naomicomp
