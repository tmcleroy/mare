// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// A program for a real NAOMI: it times the board's parts and shows the numbers on screen, a page at a time, so that a
// photo of each page brings them back. Everything naomicomp's board is built from was measured on a Dreamcast; these are
// the NAOMI's own. No operating system, no BIOS calls and no Sega code: the BIOS loads it from the net DIMM (or a
// cartridge) as it loads a game, and it takes the board from there. README.md has what each number is.
//
// The clock is the SH-4's timer 0, counting down at a quarter of the peripheral clock (50 MHz): 80 ns a tick.
typedef unsigned int u32;
typedef unsigned short u16;
typedef unsigned char u8;
typedef int s32;
#define R32(a) (*(volatile u32 *)(a))
#define R16(a) (*(volatile u16 *)(a))
#define R8(a) (*(volatile u8 *)(a))
#define PVR(r) R32(0xA05F8000u + (r))
#define ISTNRM R32(0xA05F6900u)

#include "font.h"

#define VERSION 1

// What it found, for those who read memory (naomicomp; README.md lists the words): "NBT1", the version, then the results
static volatile u32 *const kResults = (volatile u32 *)0xAC01F000u;
enum {
    R_DONE, // "DONE" when the first pass is through: then R_LOOPS.. as tests/emulators/loops.c has them
    R_LOOPS,
    R_MAGIC = R_LOOPS + 10, R_VERSION,
    R_PIO_TICKS, R_PIO_OK, R_DMA_TICKS, R_DMA_OK,
    R_SCENE_TA, R_SCENE_ISP = R_SCENE_TA + 4, R_SCENE_TSP = R_SCENE_ISP + 4, R_SCENE_END = R_SCENE_TSP + 4,
    R_FRAME = R_SCENE_END + 4, R_VBLANK, R_LINE, R_SPG_LOAD, R_SPG_VBLANK, R_SPG_CONTROL, R_FB_R_CTRL,
    R_ARM_SHORT, R_ARM_LONG, R_AICA_REG, R_SOUND_RAM,
    R_MAPLE_TICKS, R_MAPLE_REPLY,
    R_COUNT
};

static u32 Timer(void) {
    return R32(0xFFD8000Cu);
}
static void TimerStart(void) {
    R8(0xFFD80004u) &= (u8)~1u;
    R16(0xFFD80010u) = 0; // (Pφ / 4)
    R32(0xFFD80008u) = R32(0xFFD8000Cu) = 0xFFFFFFFFu;
    R8(0xFFD80004u) |= 1;
}
static void WaitTicks(u32 ticks) {
    const u32 from = Timer();
    while (from - Timer() < ticks) {
    }
}

// ---- The screen: 640 x 480, RGB565, at video memory 0x200000; text 5 x 7 drawn twice its size or more

#define FB 0xA5200000u
#define FB_OFFSET 0x200000u
#define WIDTH 640
#define HEIGHT 480
#define WHITE 0xFFFFu
#define GREY 0xA514u
#define YELLOW 0xFFE0u
#define CYAN 0x07FFu
#define BLACK 0x0000u
#define NAVY 0x0008u

static u32 g_biosTiming; // (whether the display's timing was set when the program started)
static void Screen(void) {
    // The BIOS leaves the display going (its 31 kHz mode) and showing its own frame buffer: this one is shown instead.
    // Started some other way (naomicomp's --program, a loader that leaves it unset), the timing is set here: 640 x 480,
    // 525 lines of 858 pixel clocks at 27 MHz, the usual VGA numbers
    kResults[R_SPG_LOAD] = PVR(0x0D8); // (the registers as the BIOS left them: 0 if nothing set them)
    kResults[R_SPG_VBLANK] = PVR(0x0CC);
    kResults[R_SPG_CONTROL] = PVR(0x0D0);
    kResults[R_FB_R_CTRL] = PVR(0x044);
    g_biosTiming = PVR(0x0CC) != 0;
    if (!g_biosTiming) {
        PVR(0x0D8) = 0x020C0359u; // SPG_LOAD
        PVR(0x0CC) = 0x00150208u; // SPG_VBLANK_INT
        PVR(0x0DC) = 0x00280208u; // SPG_VBLANK
        PVR(0x0D4) = 0x007E0345u; // SPG_HBLANK
        PVR(0x0E0) = 0x03F1933Fu; // SPG_WIDTH
        PVR(0x0D0) = 0x00000100u; // SPG_CONTROL: non-interlaced, 31 kHz
        PVR(0x0EC) = 0x000000A8u; // VO_STARTX
        PVR(0x0F0) = 0x00280028u; // VO_STARTY
        PVR(0x0E8) = 0x00160000u; // VO_CONTROL
        PVR(0x044) = 0x00800000u; // FB_R_CTRL: the pixel clock not halved
    }
    PVR(0x050) = FB_OFFSET;                         // FB_R_SOF1
    PVR(0x054) = FB_OFFSET + WIDTH * 2;             // FB_R_SOF2
    PVR(0x05C) = (1u << 20) | (479u << 10) | 319u;  // FB_R_SIZE: 480 lines of 320 words, nothing between them
    PVR(0x044) = (PVR(0x044) & ~0xCu) | 0x4u | 1u;  // FB_R_CTRL: RGB565, on (the rest as the BIOS set it)
    PVR(0x040) = 0;                                 // the border black
}
static void Fill(u32 x0, u32 y0, u32 w, u32 h, u16 c) {
    for (u32 y = y0; y < y0 + h && y < HEIGHT; y++) {
        volatile u16 *p = (volatile u16 *)(FB + (y * WIDTH + x0) * 2);
        for (u32 x = 0; x < w && x0 + x < WIDTH; x++) {
            p[x] = c;
        }
    }
}
static u32 g_x, g_y, g_scale = 2;
static u16 g_ink = WHITE;
static void Char(char c) {
    if (c >= 'a' && c <= 'z') {
        c = (char)(c - 32);
    }
    if (c < 32 || c > 95) {
        c = '?';
    }
    const char *g = kGlyphs[c - 32];
    for (u32 r = 0; r < 7; r++) {
        for (u32 k = 0; k < 5; k++) {
            if (g[r * 5 + k] == '#') {
                Fill(g_x + k * g_scale, g_y + r * g_scale, g_scale, g_scale, g_ink);
            }
        }
    }
    g_x += 6 * g_scale;
}
static void Text(const char *s) {
    while (*s) {
        Char(*s++);
    }
}
static void At(u32 x, u32 y) {
    g_x = x, g_y = y;
}
static void Line(void) {
    g_x = 24;
    g_y += 10 * g_scale;
}
static void Number(u32 v) {
    char b[12];
    int n = 0;
    do {
        b[n++] = (char)('0' + v % 10);
        v /= 10;
    } while (v);
    while (n) {
        Char(b[--n]);
    }
}
// v / 10^places, with that many places
static void Fixed(u32 v, int places) {
    u32 p = 1;
    for (int i = 0; i < places; i++) {
        p *= 10;
    }
    Number(v / p);
    if (places) {
        Char('.');
        u32 f = v % p;
        for (u32 d = p / 10; d; d /= 10) {
            Char((char)('0' + f / d));
            f %= d;
        }
    }
}
static void Hex(u32 v) {
    for (int i = 28; i >= 0; i -= 4) {
        Char("0123456789ABCDEF"[(v >> i) & 15]);
    }
}
// ticks of 80 ns as microseconds, two places
static void Micro(u32 ticks) {
    Fixed(ticks * 8, 2);
    Text(" US");
}
// A yes-or-no result: RIGHT or WRONG
static void Check(const char *label, u32 ok) {
    g_ink = GREY;
    Text(label);
    g_x = 400;
    g_ink = WHITE;
    Text(ok ? "RIGHT" : "WRONG");
    Line();
}
static void Row(const char *label, u32 ticks) {
    g_ink = GREY;
    Text(label);
    g_x = 400;
    g_ink = WHITE;
    if (ticks == 0xFFFFFFFFu) {
        Text("NO ANSWER");
    } else {
        Micro(ticks);
    }
    Line();
}

// ---- 1. The CPU and memory: the loops of tests/emulators/loops.c, timed the same way (CPU cycles a turn, x 100)

static u32 Chain(u32 at, u32 turns) {
    const u32 from = Timer();
    __asm__ volatile("1: mov.l @%0, %0\n dt %1\n bf 1b\n" : "+r"(at), "+r"(turns) : : "t");
    return from - Timer();
}
static u32 Stores(u32 at, u32 step, u32 turns) {
    const u32 from = Timer();
    __asm__ volatile("1: mov.l %0, @%0\n dt %1\n bf/s 1b\n add %2, %0\n" : "+r"(at), "+r"(turns) : "r"(step) : "t", "memory");
    return from - Timer();
}
#define REPEAT16(x) x x x x x x x x x x x x x x x x
static u32 Reads(u32 at, u32 turns) {
    const u32 from = Timer();
    u32 v;
    __asm__ volatile("1:\n" REPEAT16("mov.l @%0, %2\n") "dt %1\n bf 1b\n" : "+r"(at), "+r"(turns), "=&r"(v) : : "t");
    return from - Timer();
}
static u32 Writes(u32 at, u32 turns) {
    const u32 from = Timer();
    __asm__ volatile("1:\n" REPEAT16("mov.l %0, @%0\n") "dt %1\n bf 1b\n" : "+r"(at), "+r"(turns) : : "t", "memory");
    return from - Timer();
}
static void Link(u32 at, u32 step, u32 count, u32 as) {
    for (u32 i = 0; i < count; i++) {
        R32((at | 0xA0000000u) + i * step) = as + (i + 1 == count ? 0 : (i + 1) * step);
    }
}
static void Loops(void) {
    u32 t[10], n = 0;
    Link(0x0C100000u, 32, 1, 0x8C100000u);
    t[n++] = Chain(0x8C100000u, 65536) * 100 / (65536 / 16);
    Link(0x0C100000u, 32, 8192, 0x8C100000u);
    t[n++] = Chain(0x8C100000u, 65536) * 100 / (65536 / 16);
    Link(0x0C100000u, 4128, 2048, 0x8C100000u);
    t[n++] = Chain(0x8C100000u, 65536) * 100 / (65536 / 16);
    Link(0x0C100000u, 32, 8192, 0xAC100000u);
    t[n++] = Chain(0xAC100000u, 65536) * 100 / (65536 / 16);
    t[n++] = Stores(0x8C100000u, 32, 65536) * 100 / (65536 / 16);
    t[n++] = Stores(0xAC100000u, 4, 65536) * 100 / (65536 / 16);
    t[n++] = Reads(0xA05F689Cu, 4096) * 100 / (65536 / 16);
    t[n++] = Reads(0xA05F8000u, 4096) * 100 / (65536 / 16);
    t[n++] = Reads(0xA4000000u, 4096) * 100 / (65536 / 16);
    t[n++] = Writes(0xA4400000u, 4096) * 100 / (65536 / 16);
    for (u32 i = 0; i < n; i++) {
        kResults[R_LOOPS + i] = t[i];
    }
}
static const char *const kLoopNames[10] = {
    "LOAD, IN THE CACHE", "LOAD, A NEW LINE", "LOAD, A NEW ROW", "LOAD PAST THE CACHE", "STORE, LINES WRITTEN BACK",
    "STORE PAST THE CACHE", "SYSTEM BUS REGISTER", "POWERVR2 REGISTER", "TEXTURE MEMORY, READ", "TEXTURE MEMORY, WRITTEN",
};

// ---- 2. The cartridge (or the DIMM): 16-bit reads through the ROM board's port, and a G1 DMA

#define PATTERN_AT 0x100000u   // (where make_rom.py put a known pattern in the image: word i is Pattern(i))
#define PATTERN_WORDS 0x20000u // (512 KB)
static u32 Pattern(u32 i) {
    return (i * 0x9E3779B1u) ^ (i >> 3);
}
static void Cart(void) {
    // PIO: ROM_OFFSET (bit 31: go on to the next word by itself), then ROM_DATA a half-word at a time
    R32(0xA05F7000u) = 0x8000u | (PATTERN_AT >> 16);
    R32(0xA05F7004u) = PATTERN_AT & 0xFFFFu;
    u32 ok = 1;
    const u32 from = Timer();
    for (u32 i = 0; i < 4096; i++) {
        const u32 lo = R16(0xA05F7008u), hi = R16(0xA05F7008u);
        ok &= (lo | (hi << 16)) == Pattern(i);
    }
    kResults[R_PIO_TICKS] = from - Timer(); // (8192 reads)
    kResults[R_PIO_OK] = ok;
    // G1 DMA: DMA_OFFSET, then the system bus's GD-DMA registers, 256 KB into main RAM
    R32(0xA05F700Cu) = PATTERN_AT >> 16;
    R32(0xA05F7010u) = PATTERN_AT & 0xFFFFu;
    for (u32 i = 0; i < 0x10000u; i++) {
        R32(0xACD00000u + i * 4) = 0;
    }
    ISTNRM = 1u << 14;
    R32(0xA05F7404u) = 0x0CD00000u; // GDSTAR
    R32(0xA05F7408u) = 0x40000u;    // GDLEN
    R32(0xA05F740Cu) = 1;           // GDDIR: into RAM
    R32(0xA05F7414u) = 1;           // GDEN
    const u32 start = Timer();
    R32(0xA05F7418u) = 1;           // GDST
    while ((R32(0xA05F7418u) & 1) && start - Timer() < 12500000u) {
    }
    const u32 end = Timer();
    kResults[R_DMA_TICKS] = (R32(0xA05F7418u) & 1) ? 0xFFFFFFFFu : start - end;
    ok = 1;
    for (u32 i = 0; i < 0x10000u; i++) {
        ok &= R32(0xACD00000u + i * 4) == Pattern(i);
    }
    kResults[R_DMA_OK] = ok;
}

// ---- 3. The graphics chip: four scenes of this program's own, sent to the tile accelerator and drawn

#define TILES_X 20
#define TILES_Y 15
#define OL 0x000000u        // the object lists (opaque, then translucent: 16 words a tile each)
#define OPB_BYTES 64u
#define REGIONS 0x100000u   // the region array
#define PARAMS 0x300000u    // the polygons' parameters (the background's first)
#define TEXTURE64 0xC00000u // a 256 x 256 texture, in the 64-bit area

static void Sq(const u32 *w) { // 32 bytes to the tile accelerator, through a store queue
    static u32 which;
    volatile u32 *q = (volatile u32 *)(0xE0000000u + (which & 1) * 32);
    which++;
    for (int i = 0; i < 8; i++) {
        q[i] = w[i];
    }
    __asm__ volatile("pref @%0" : : "r"(q) : "memory");
}
static u32 F(float f) {
    union {
        float f;
        u32 u;
    } v = {f};
    return v.u;
}
// A polygon's header: list 0 opaque or 2 translucent; textured or not
static void Header(u32 list, int textured) {
    u32 w[8] = {0};
    w[0] = 0x80000000u | (list << 24) | (1u << 23) | (1u << 1) | (textured ? 1u << 3 : 0); // polygon, gouraud
    w[1] = (6u << 29) | (1u << 23) | (textured ? 1u << 25 : 0);                            // depth: greater or equal
    w[2] = list == 2 ? (4u << 29) | (5u << 26) | (1u << 20) : (1u << 29);                // the blend
    w[2] |= 2u << 22;                                                                     // no fog
    if (textured) {
        w[2] |= (1u << 13) | (1u << 6) | (5u << 3) | 5u; // bilinear, modulated, 256 x 256
        w[3] = (1u << 27) | (TEXTURE64 >> 3);             // RGB565, twiddled
    }
    Sq(w);
}
static void Vertex(float x, float y, float z, float u, float v, u32 argb, int last, int textured) {
    u32 w[8] = {0};
    w[0] = 0xE0000000u | (last ? 1u << 28 : 0);
    w[1] = F(x), w[2] = F(y), w[3] = F(z);
    if (textured) {
        w[4] = F(u), w[5] = F(v), w[6] = argb;
    } else {
        w[6] = argb;
    }
    Sq(w);
}
static void EndList(void) {
    const u32 w[8] = {0};
    Sq(w);
}
static void Quad(float x0, float y0, float x1, float y1, float z, u32 argb, int textured) {
    Vertex(x0, y0, z, 0, 0, argb, 0, textured);
    Vertex(x1, y0, z, 1, 0, argb, 0, textured);
    Vertex(x0, y1, z, 0, 1, argb, 0, textured);
    Vertex(x1, y1, z, 1, 1, argb, 1, textured);
}
static u32 g_seed = 1;
static u32 Random(void) {
    g_seed = g_seed * 1103515245u + 12345u;
    return g_seed >> 8;
}
// The scene: 0 many small triangles, 1 eight screens of opaque fill, 2 sixteen translucent layers, 3 four textured layers
static void Send(int scene) {
    g_seed = 1;
    if (scene == 0) {
        Header(0, 0);
        for (u32 i = 0; i < 2000; i++) {
            const float x = (float)(Random() % 600), y = (float)(Random() % 440), z = 0.5f + (float)(i) / 8000.0f;
            const u32 c = 0xFF000000u | (Random() & 0xFFFFFFu);
            Vertex(x, y, z, 0, 0, c, 0, 0);
            Vertex(x + 24, y + 6, z, 0, 0, c, 0, 0);
            Vertex(x + 8, y + 30, z, 0, 0, c, 1, 0);
        }
        EndList();
    } else if (scene == 1) {
        Header(0, 0);
        for (u32 i = 0; i < 8; i++) {
            Quad(0, 0, 640, 480, 0.1f + (float)i / 16.0f, 0xFF000000u | (i * 0x1F1F1Fu), 0);
        }
        EndList();
    } else if (scene == 2) {
        Header(0, 0);
        Quad(0, 0, 640, 480, 0.01f, 0xFF102040u, 0);
        EndList();
        Header(2, 0);
        for (u32 i = 0; i < 16; i++) {
            Quad(16.0f * i, 12.0f * i, 640 - 16.0f * i, 480 - 12.0f * i, 0.2f + (float)i / 32.0f, 0x30000000u | (Random() & 0xFFFFFFu), 0);
        }
        EndList();
    } else {
        Header(0, 1);
        for (u32 i = 0; i < 4; i++) {
            Quad(0, 0, 640, 480, 0.1f + (float)i / 8.0f, 0xFFFFFFFFu, 1);
        }
        EndList();
    }
}
static int g_hasTranslucent;
static void Regions(void) {
    for (u32 y = 0; y < TILES_Y; y++) {
        for (u32 x = 0; x < TILES_X; x++) {
            const u32 t = y * TILES_X + x;
            volatile u32 *r = (volatile u32 *)(0xA5000000u + REGIONS + t * 24);
            r[0] = (t + 1 == TILES_X * TILES_Y ? 0x80000000u : 0) | (y << 8) | (x << 2);
            r[1] = OL + t * OPB_BYTES;
            r[2] = 0x80000000u;
            r[3] = g_hasTranslucent ? OL + TILES_X * TILES_Y * OPB_BYTES + t * OPB_BYTES : 0x80000000u;
            r[4] = 0x80000000u;
            r[5] = 0x80000000u;
        }
    }
}
static void Texture(void) {
    // a checkerboard of 32-texel squares, twiddled (the texel at x, y is at the bits of x and y interleaved)
    for (u32 i = 0; i < 256 * 256; i += 2) {
        u32 pair = 0;
        for (u32 k = 0; k < 2; k++) {
            const u32 n = i + k;
            u32 x = 0, y = 0;
            for (u32 b = 0; b < 8; b++) {
                y |= ((n >> (2 * b)) & 1) << b;
                x |= ((n >> (2 * b + 1)) & 1) << b;
            }
            const u16 c = (((x >> 5) ^ (y >> 5)) & 1) ? 0xF800u : 0xFFFFu;
            pair |= (u32)c << (16 * k);
        }
        R32(0xA4000000u + TEXTURE64 + i * 2) = pair;
    }
}
static void Background(u32 argb) {
    volatile u32 *p = (volatile u32 *)(0xA5000000u + PARAMS);
    p[0] = 0x80000000u, p[1] = (1u << 29) | (2u << 22), p[2] = 0;
    const float xy[3][2] = {{0, 0}, {640, 0}, {0, 480}};
    for (int i = 0; i < 3; i++) {
        p[3 + i * 4] = F(xy[i][0]), p[4 + i * 4] = F(xy[i][1]), p[5 + i * 4] = F(0.0001f), p[6 + i * 4] = argb;
    }
}
// Draws a scene into the screen's frame buffer; its times into the results
static void Scene(int scene) {
    g_hasTranslucent = scene == 2;
    // The tile accelerator: where its lists and parameters go, then LIST_INIT
    PVR(0x124) = OL;                                  // TA_OL_BASE
    PVR(0x128) = PARAMS + 0x40;                       // TA_ISP_BASE
    PVR(0x12C) = REGIONS;                             // TA_OL_LIMIT
    PVR(0x130) = PARAMS + 0x100000u;                  // TA_ISP_LIMIT
    PVR(0x13C) = ((TILES_Y - 1) << 16) | (TILES_X - 1); // TA_GLOB_TILE_CLIP
    PVR(0x140) = (2u << 8) | 2u;                      // TA_ALLOC_CTRL: 16 words for opaque and translucent
    PVR(0x164) = OL + 2 * TILES_X * TILES_Y * OPB_BYTES; // TA_NEXT_OPB_INIT
    PVR(0x144) = 0x80000000u;                         // TA_LIST_INIT
    (void)PVR(0x144);
    R32(0xFF000038u) = R32(0xFF00003Cu) = 0x10; // (the store queues to the tile accelerator)
    ISTNRM = 0xFFFFFFFFu;
    const u32 from = Timer();
    Send(scene);
    const u32 lists = (1u << 7) | (g_hasTranslucent ? 1u << 9 : 0);
    while ((ISTNRM & lists) != lists && from - Timer() < 12500000u) {
    }
    kResults[R_SCENE_TA + scene] = from - Timer();
    // The render
    Regions();
    Background(0xFF101830u);
    PVR(0x020) = PARAMS;                       // PARAM_BASE
    PVR(0x02C) = REGIONS;                      // REGION_BASE
    PVR(0x030) = 0x101;                        // SPAN_SORT_CFG
    PVR(0x048) = 1;                            // FB_W_CTRL: RGB565
    PVR(0x04C) = WIDTH * 2 / 8;                // FB_W_LINESTRIDE
    PVR(0x060) = FB_OFFSET;                    // FB_W_SOF1
    PVR(0x064) = FB_OFFSET + WIDTH * 2;        // FB_W_SOF2
    PVR(0x068) = (WIDTH - 1) << 16;            // FB_X_CLIP
    PVR(0x06C) = (HEIGHT - 1) << 16;           // FB_Y_CLIP
    PVR(0x074) = 0;                            // FPU_SHAD_SCALE
    PVR(0x078) = F(1.0f);                      // FPU_CULL_VAL
    PVR(0x07C) = 0x0027DF77u;                  // FPU_PARAM_CFG: six-word region entries
    PVR(0x080) = 7;                            // HALF_OFFSET
    PVR(0x084) = 0;                            // FPU_PERP_VAL
    PVR(0x088) = F(0.0001f);                   // ISP_BACKGND_D
    PVR(0x08C) = 1u << 24;                     // ISP_BACKGND_T: at PARAM_BASE, a word for the colour after x y z
    PVR(0x098) = 0x00800408u;                  // ISP_FEED_CFG: translucent polygons sorted
    PVR(0x0E4) = 0;                            // TEXT_CONTROL
    PVR(0x0F4) = 0x400;                        // SCALER_CTL: 1 to 1
    ISTNRM = 0xFFFFFFFFu;
    const u32 start = Timer();
    PVR(0x014) = 0xFFFFFFFFu; // STARTRENDER
    u32 isp = 0, tsp = 0;
    while (start - Timer() < 12500000u) {
        const u32 s = ISTNRM, now = Timer();
        if ((s & 2) && !isp) {
            isp = start - now;
        }
        if (s & 4) {
            tsp = start - now;
            break;
        }
    }
    const u32 end = Timer();
    while (!(ISTNRM & 1) && start - Timer() < 12500000u) {
    }
    kResults[R_SCENE_ISP + scene] = isp;
    kResults[R_SCENE_TSP + scene] = tsp ? tsp : 0xFFFFFFFFu;
    kResults[R_SCENE_END + scene] = (ISTNRM & 1) ? start - Timer() : 0xFFFFFFFFu;
    (void)end;
}

// ---- 4. The picture's timing: the vertical blank and the line, from the interrupts' bits

static void Edge(u32 bit, u32 limit) {
    const u32 from = Timer();
    ISTNRM = bit;
    while (!(ISTNRM & bit) && from - Timer() < limit) {
    }
}
static void Frames(void) {
    const u32 second = 12500000u;
    Edge(1u << 3, second);
    const u32 from = Timer();
    for (int i = 0; i < 60; i++) {
        Edge(1u << 3, second);
    }
    kResults[R_FRAME] = (from - Timer()) / 60; // (a frame, from vertical blank to vertical blank)
    Edge(1u << 3, second);
    const u32 in = Timer();
    Edge(1u << 4, second);
    kResults[R_VBLANK] = in - Timer(); // (the vertical blank's length)
    // (a line: SPG_STATUS's line number going on 100 times)
    u32 was = PVR(0x10C) & 0x3FF;
    while ((PVR(0x10C) & 0x3FF) == was) {
    }
    was = PVR(0x10C) & 0x3FF;
    const u32 line = Timer();
    for (int i = 0; i < 100; i++) {
        while ((PVR(0x10C) & 0x3FF) == was) {
        }
        was = PVR(0x10C) & 0x3FF;
    }
    kResults[R_LINE] = line - Timer(); // (100 lines: hundredths of a tick a line)
}

// ---- 5. The sound board: the ARM7's speed over a loop, and what the SH-4's reads of the AICA cost

// ldr r0, [pc, #0x14]; 1: subs r0, r0, #1; bne 1b; ldr r1, [pc, #0xC]; str r1, [pc, #0xC]; b .; (pad); count; "DONE"; 0
static const u32 kArm[10] = {0xE59F0014u, 0xE2500001u, 0x1AFFFFFDu, 0xE59F100Cu, 0xE58F100Cu, 0xEAFFFFFEu, 0, 0, 0x444F4E45u, 0};
static u32 ArmLoop(u32 turns) {
    R32(0xA0702C00u) = 1; // the ARM held
    for (u32 i = 0; i < 10; i++) {
        R32(0xA0800000u + i * 4) = i == 7 ? turns : kArm[i];
    }
    WaitTicks(1000);
    const u32 from = Timer();
    R32(0xA0702C00u) = 0;
    u32 took = 0xFFFFFFFFu;
    while (from - Timer() < 25000000u) {
        WaitTicks(25); // (not too many reads in the ARM's way)
        if (R32(0xA0800024u) == 0x444F4E45u) {
            took = from - Timer();
            break;
        }
    }
    R32(0xA0702C00u) = 1;
    return took;
}
static void Sound(void) {
    kResults[R_ARM_SHORT] = ArmLoop(100000);
    kResults[R_ARM_LONG] = ArmLoop(1100000);
    kResults[R_AICA_REG] = Reads(0xA0702C00u, 256);  // (4096 reads of a register)
    kResults[R_SOUND_RAM] = Reads(0xA0810000u, 256); // (4096 reads of sound RAM)
}

// ---- 6. The MIE (the I/O's microcontroller, on maple port A): a request and its answer, by maple DMA

static void Maple(void) {
    volatile u32 *table = (volatile u32 *)0xACE00000u, *reply = (volatile u32 *)0xACE00100u;
    reply[0] = 0xFFFFFFFFu;
    table[0] = 0x80000000u;          // the last (and only) frame, port A, no words after the header
    table[1] = 0x0CE00100u;          // where the answer goes
    table[2] = 0x82u | (0x20u << 8); // 0x82 (the MIE's name), to port A's main unit, from the host
    R32(0xA05F6C80u) = 0xC3500000u;  // MSYS: 2 Mbps, the time-out
    R32(0xA05F6C10u) = 0;            // MDTSEL: started by software
    R32(0xA05F6C14u) = 1;            // MDEN
    R32(0xA05F6C04u) = 0x0CE00000u;  // MDSTAR
    ISTNRM = 1u << 12;
    const u32 from = Timer();
    R32(0xA05F6C18u) = 1; // MDST
    while (!(ISTNRM & (1u << 12)) && from - Timer() < 12500000u) {
    }
    kResults[R_MAPLE_TICKS] = (ISTNRM & (1u << 12)) ? from - Timer() : 0xFFFFFFFFu;
    kResults[R_MAPLE_REPLY] = reply[0];
}

// ---- The pages

static void Title(const char *name, u32 page, u32 pages) {
    Fill(0, 0, WIDTH, 56, NAVY);
    g_scale = 3, g_ink = YELLOW;
    At(24, 14);
    Text(name);
    g_scale = 2, g_ink = GREY;
    At(470, 20);
    Text("PAGE ");
    Number(page);
    Char('/');
    Number(pages);
    At(24, 72);
    g_ink = WHITE;
}
static void Footer(void) {
    g_ink = CYAN;
    At(24, 444);
    Text("NAOMI BOARD TEST V");
    Number(VERSION);
    Text(" - NAOMICOMP - NEXT PAGE IN 15 S");
}
#define PAGES 6
static void Page(u32 page) {
    Fill(0, 0, WIDTH, HEIGHT, BLACK);
    if (page == 1) {
        Title("CPU AND MEMORY", page, PAGES);
        g_ink = GREY;
        Text("CPU CYCLES A TURN OF EACH LOOP");
        Line();
        Line();
        for (u32 i = 0; i < 10; i++) {
            g_ink = GREY;
            Text(kLoopNames[i]);
            g_x = 400;
            g_ink = WHITE;
            Fixed(kResults[R_LOOPS + i], 2);
            Line();
        }
    } else if (page == 2) {
        Title("CARTRIDGE", page, PAGES);
        Row("8192 16-BIT READS", kResults[R_PIO_TICKS]);
        Check("  THE DATA", kResults[R_PIO_OK]);
        Line();
        Row("DMA OF 256 KB", kResults[R_DMA_TICKS]);
        Check("  THE DATA", kResults[R_DMA_OK]);
    } else if (page == 3) {
        // (the last scene's picture beside the numbers; its times the first pass's, as on every page)
        u32 kept[4];
        for (u32 i = 0; i < 4; i++) {
            kept[i] = kResults[R_SCENE_TA + 3 + i * 4];
        }
        Scene(3);
        for (u32 i = 0; i < 4; i++) {
            kResults[R_SCENE_TA + 3 + i * 4] = kept[i];
        }
        Fill(0, 64, 540, 370, BLACK); // (the picture shows to the right)
        Title("GRAPHICS CHIP", page, PAGES);
        static const char *const kScenes[4] = {"2000 TRIANGLES", "8 OPAQUE SCREENS", "16 TRANSLUCENT", "4 TEXTURED"};
        for (u32 s = 0; s < 4; s++) {
            g_ink = YELLOW;
            Text(kScenes[s]);
            Line();
            Row("  POLYGONS SENT", kResults[R_SCENE_TA + s]);
            Row("  RENDER, ISP DONE", kResults[R_SCENE_ISP + s]);
            Row("  RENDER, TSP DONE", kResults[R_SCENE_TSP + s]);
        }
    } else if (page == 4) {
        Title("PICTURE TIMING", page, PAGES);
        Row("A FRAME", kResults[R_FRAME]);
        Row("THE VERTICAL BLANK", kResults[R_VBLANK]);
        g_ink = GREY, Text("A LINE"), g_x = 400, g_ink = WHITE, Fixed(kResults[R_LINE] * 8 / 100, 2), Text(" US"), Line();
        Line();
        g_ink = GREY, Text("SPG_LOAD"), g_x = 400, g_ink = WHITE, Hex(kResults[R_SPG_LOAD]), Line();
        g_ink = GREY, Text("SPG_VBLANK_INT"), g_x = 400, g_ink = WHITE, Hex(kResults[R_SPG_VBLANK]), Line();
        g_ink = GREY, Text("SPG_CONTROL"), g_x = 400, g_ink = WHITE, Hex(kResults[R_SPG_CONTROL]), Line();
        g_ink = GREY, Text("FB_R_CTRL"), g_x = 400, g_ink = WHITE, Hex(kResults[R_FB_R_CTRL]), Line();
        g_ink = GREY, Text(g_biosTiming ? "(AS THE BIOS SET THEM)" : "(UNSET: THIS PROGRAM SET VGA TIMING)"), Line();
    } else if (page == 5) {
        Title("SOUND BOARD", page, PAGES);
        Row("ARM7, 100000 TURNS", kResults[R_ARM_SHORT]);
        Row("ARM7, 1100000 TURNS", kResults[R_ARM_LONG]);
        if (kResults[R_ARM_SHORT] != 0xFFFFFFFFu && kResults[R_ARM_LONG] != 0xFFFFFFFFu) {
            // (a million turns more: ticks of 80 ns, so ns a turn = ticks * 80 / 10^6, given in hundredths)
            g_ink = GREY, Text("  A TURN"), g_x = 400, g_ink = WHITE;
            Fixed((kResults[R_ARM_LONG] - kResults[R_ARM_SHORT]) / 125, 2);
            Text(" NS"), Line();
        }
        Line();
        Row("4096 AICA REGISTER READS", kResults[R_AICA_REG]);
        Row("4096 SOUND RAM READS", kResults[R_SOUND_RAM]);
    } else {
        Title("I/O (MIE)", page, PAGES);
        Row("MAPLE REQUEST TO ANSWER", kResults[R_MAPLE_TICKS]);
        g_ink = GREY, Text("  THE ANSWER'S FIRST WORD"), g_x = 400, g_ink = WHITE, Hex(kResults[R_MAPLE_REPLY]), Line();
        Line();
        g_ink = GREY;
        Text("JVS INPUT READ: NOT YET");
        Line();
    }
    Footer();
}

void Main(void) {
    R32(0xFF00001Cu) = 0x0000090Du; // both caches on and emptied, RAM written back
    for (volatile int i = 0; i < 100; i++) {
    }
    R32(0xFF00001Cu) = 0x00000105u;
    for (volatile int i = 0; i < 100; i++) {
    }
    TimerStart();
    for (u32 i = 0; i < R_COUNT; i++) {
        kResults[i] = 0;
    }
    kResults[R_MAGIC] = 0x3154424Eu; // "NBT1"
    kResults[R_VERSION] = VERSION;
    Screen();
    Fill(0, 0, WIDTH, HEIGHT, BLACK);
    g_scale = 3;
    At(24, 200);
    Text("MEASURING...");
    Loops();
    Cart();
    Texture();
    for (int s = 0; s < 4; s++) {
        Scene(s);
    }
    Frames();
    Sound();
    Maple();
    kResults[R_DONE] = 0x444F4E45u; // "DONE"
    for (u32 page = 1;; page = page % PAGES + 1) {
        Page(page);
        for (u32 i = 0; i < 15; i++) {
            WaitTicks(12500000u);
        }
    }
}
