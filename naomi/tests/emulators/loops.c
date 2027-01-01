// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// How long an emulator's SH-4 takes over loops that skmp's tests timed on a Dreamcast (shrike4-rtl's caches-sq.md 6.1 and
// bsc-memmap.md 6.4): each result is CPU cycles a turn, times 100, from timer 0. loops.py has the console's.
typedef unsigned int u32;
typedef unsigned short u16;
typedef unsigned char u8;
#define R32(a) (*(volatile u32 *)(a))
#define R16(a) (*(volatile u16 *)(a))
#define R8(a) (*(volatile u8 *)(a))
#define RESULTS ((volatile u32 *)0xAC01F000u)

static void Put(char c) {
    while (!(R16(0xFFE80010u) & 0x20)) {
    }
    R8(0xFFE8000Cu) = (u8)c;
    (void)R16(0xFFE80010u);
    R16(0xFFE80010u) = (u16)~0x60u;
}
static void Hex(u32 v) {
    for (int i = 28; i >= 0; i -= 4) {
        Put("0123456789ABCDEF"[(v >> i) & 15]);
    }
}
static u32 Timer(void) {
    return R32(0xFFD8000Cu);
}
// A chain of `turns` loads, each from where the one before said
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
static u32 Reads(u32 at, u32 turns) { // (16 a turn)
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

void Main(void) {
    R16(0xFFE80008u) = 0;
    R16(0xFFE80000u) = 0;
    R8(0xFFE80004u) = 0;
    R16(0xFFE80018u) = 0;
    R16(0xFFE80008u) = 0x30;
    R32(0xFF00001Cu) = 0x0000090Du; // both caches on, emptied; RAM written back (CCR.CB), as KallistiOS has it
    for (volatile int i = 0; i < 100; i++) {
    }
    R32(0xFF00001Cu) = 0x00000105u;
    for (volatile int i = 0; i < 100; i++) {
    }
    R8(0xFFD80004u) &= (u8)~1u;
    R16(0xFFD80010u) = 0; // (a tick is 16 CPU cycles)
    R32(0xFFD80008u) = R32(0xFFD8000Cu) = 0xFFFFFFFFu;
    R8(0xFFD80004u) |= 1;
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
        RESULTS[i + 1] = t[i];
    }
    RESULTS[0] = 0x444F4E45u;
    Put('\n');
    for (u32 i = 0; i < n; i++) {
        Put('L');
        Put(' ');
        Hex(t[i]);
        Put('\n');
    }
    Put('E');
    Put('N');
    Put('D');
    Put('\n');
    for (;;) {
    }
}
