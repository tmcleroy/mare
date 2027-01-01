// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Draws one kept scene on a Dreamcast, real or emulated, and says what came of it: the polygons go to the tile accelerator
// as a game sends them, with video memory as the capture had it, the render is started and timed, and the frame buffer
// goes out of the serial port. No operating system and no Sega code. (make_scene.py has the scene's layout.)
typedef unsigned int u32;
typedef unsigned short u16;
typedef unsigned char u8;
#define R32(a) (*(volatile u32 *)(a))
#define R16(a) (*(volatile u16 *)(a))
#define R8(a) (*(volatile u8 *)(a))
#define PVR(r) R32(0xA05F8000u + (r))

struct Scene {
    u32 magic, vram, regs, ta, taBytes, frame, stride, lines, objects, params;
};
#define SCENE ((const struct Scene *)0x8C020000u)
#define RESULT ((volatile u32 *)0xAC01F000u) // (for those who read memory instead: "DONE", the time)

static void Put(char c) {
    while (!(R16(0xFFE80010u) & 0x20)) {
    }
    R8(0xFFE8000Cu) = (u8)c;
    (void)R16(0xFFE80010u);
    R16(0xFFE80010u) = (u16)~0x60u;
}
static void Text(const char *s) {
    while (*s) {
        Put(*s++);
    }
}
static void Hex(u32 v) {
    for (int i = 28; i >= 0; i -= 4) {
        Put("0123456789ABCDEF"[(v >> i) & 15]);
    }
}

void Main(void) {
    // the serial port: 8 bits, as fast as it goes
    R16(0xFFE80008u) = 0;
    R16(0xFFE80000u) = 0;
    R8(0xFFE80004u) = 0;
    R16(0xFFE80018u) = 6;
    for (volatile int i = 0; i < 1000; i++) {
    }
    R16(0xFFE80018u) = 0;
    R16(0xFFE80008u) = 0x30;

    const struct Scene *s = SCENE;
    const u32 *regs = (const u32 *)s->regs;
    PVR(0x008) = 7;
    PVR(0x008) = 0;
    for (u32 r = 0x18; r < 0x2000; r += 4) {
        // (not the ones that start something, or only say how things are)
        if (r == 0x10C || (r >= 0x134 && r <= 0x138) || r == 0x144 || r == 0x14C || (r >= 0x160 && r < 0x200 && r != 0x164) || (r >= 0x400 && r < 0x1000)) {
            continue;
        }
        PVR(r) = regs[r / 4];
    }
    // Video memory as it was: textures, and the lists the capture's own tile accelerator made
    const u32 *from = (const u32 *)s->vram;
    volatile u32 *to = (volatile u32 *)0xA5000000u;
    for (u32 n = 0x800000u / 4; n; n--) {
        *to++ = *from++;
    }
    // (and the same bytes the other way round, 64 bits wide, as games send textures: MAME keeps the two apart)
    from = (const u32 *)s->vram;
    to = (volatile u32 *)0xA4000000u;
    for (u32 n = 0; n < 0x400000u / 4; n++) {
        *to++ = from[n];
        *to++ = from[n + 0x400000u / 4];
    }
    // The polygons, 32 bytes at a time through a store queue. (None: the render is of the lists in video memory, as a
    // console draws a capture; for an emulator that reads them from there, as the chip does)
    if (s->taBytes) {
        R32(0xFF000038u) = R32(0xFF00003Cu) = 0x10;
        PVR(0x124) = s->objects; // (this frame's lists: the registers were on to the next one's)
        PVR(0x128) = s->params;
        PVR(0x144) = 0x80000000u;
        (void)PVR(0x144);
    }
    const u32 *p = (const u32 *)s->ta;
    for (u32 n = s->taBytes / 32; n; n--) {
        u32 *q = (u32 *)0xE0000000u;
        for (int i = 0; i < 8; i++) {
            q[i] = *p++;
        }
        __asm__ volatile("pref @%0" : : "r"(q));
    }
    for (volatile int i = 0; i < 200000; i++) {
    }
    R32(0xA05F6900u) = 0xFFFFFFFFu;
    // Timer 0 at a quarter of 50 MHz: 80 ns
    R8(0xFFD80004u) &= (u8)~1u;
    R16(0xFFD80010u) = 0;
    R32(0xFFD80008u) = R32(0xFFD8000Cu) = 0xFFFFFFFFu;
    R8(0xFFD80004u) |= 1;
    const u32 start = R32(0xFFD8000Cu);
    PVR(0x014) = 0xFFFFFFFFu;
    u32 end = start;
    while (!(R32(0xA05F6900u) & 4) && start - end < 12500000u) { // (the TSP's end, or a second)
        end = R32(0xFFD8000Cu);
    }
    end = R32(0xFFD8000Cu);
    // (some write the picture back a little after they say it is done)
    while (end - R32(0xFFD8000Cu) < 1250000u) {
    }
    RESULT[1] = start - end;
    RESULT[0] = 0x444F4E45u;
    Text("\nTIME ");
    Hex(start - end);
    Text("\nFRAME\n");
    for (u32 y = 0; y < 480; y++) {
        for (u32 x = 0; x < 1280; x += 4) {
            Hex(R32(0xA5000000u + ((s->frame + y * s->stride + x) & 0x7FFFFCu)));
        }
        Put('\n');
    }
    Text("END\n");
    for (;;) {
    }
}
