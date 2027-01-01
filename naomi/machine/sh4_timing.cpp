// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
#include "sh4_timing.h"

#include <iterator>
#include <algorithm>
#include <cstring>

namespace naomicomp {

namespace {

// --- What each instruction is to the pipeline ---

// The issue groups (SH-4 manual, 8.3). Mt goes with anything but Co; Ex, Ls and Fe with any other than their own; Co
// alone. Br (the branches relative to PC) as Mt, but two branches do not go together
enum Group : uint8_t { Mt, Ex, Ls, Fe, Co, Br };

enum Flags : uint32_t {
    kReadsT = 1u << 0,
    kWritesT = 1u << 1,
    kFlags = 1u << 2,      // (T, S, Q or M: what stc sr waits for)
    kSystemW = 1u << 3,    // writes a control register or PR
    kSystemR = 1u << 4,    // reads one (held for two cycles after a write of any)
    kStcSr = 1u << 5,
    kMemory = 1u << 6,
    kShift = 1u << 7,      // shad, shld: wait out an integer load's memory cycle
    kMacW6 = 1u << 8,      // the multiplier: a multiply
    kMacW5 = 1u << 9,      // clrmac, lds mach / macl
    kMacR = 1u << 10,      // sts mach / macl,Rn
    kMacStore = 1u << 11,  // sts.l
    kFpu = 1u << 12,       // decoded by the FPU (reads its mode)
    kFpscrW = 1u << 13,
    kFpscrR = 1u << 14,
    kRegisterJump = 1u << 15,
    kRelative = 1u << 16,
    kDelayed = 1u << 17,
    kFreeze2 = 1u << 18,   // ocbi, ocbp, ldtlb: everything stops for two cycles after
    kWriteBack = 1u << 19, // ocbwb: a memory access in the next cycle loses one
    kRefetch = 1u << 20,   // ldc sr: what follows is fetched again
    kArray = 1u << 21,     // uses the FPU's multiplier array
};

// The operands, a letter each: registers read (n, m, 0: Rn, Rm, R0), and written (n: an ALU's result; N: a load's; c: a
// plain copy's; 3: a result that comes late; 2: with the instruction's own last cycle; +: Rn's update; *: Rm's; Z: R0's
// load; 0: R0 by an ALU)
struct Form {
    uint16_t mask, match;
    Group group;
    uint8_t cycles;
    const char *reads, *writes;
    uint32_t flags;
};

constexpr uint32_t kTw = kWritesT | kFlags;
const Form kForms[] = {
    {0xF00F, 0x6003, Mt, 1, "m", "c", 0}, // mov Rm,Rn
    {0xFFFF, 0x0009, Mt, 1, "", "", 0},   // nop
    {0xFFFF, 0x0000, Mt, 1, "", "", 0},   // (goes by as one: machine/sh4.cpp)
    {0xFF00, 0x8800, Mt, 1, "0", "", kTw}, {0xF00F, 0x3000, Mt, 1, "nm", "", kTw}, {0xF00F, 0x3002, Mt, 1, "nm", "", kTw},
    {0xF00F, 0x3003, Mt, 1, "nm", "", kTw}, {0xF00F, 0x3006, Mt, 1, "nm", "", kTw}, {0xF00F, 0x3007, Mt, 1, "nm", "", kTw},
    {0xF0FF, 0x4011, Mt, 1, "n", "", kTw}, {0xF0FF, 0x4015, Mt, 1, "n", "", kTw}, {0xF00F, 0x200C, Mt, 1, "nm", "", kTw},
    {0xF00F, 0x2008, Mt, 1, "nm", "", kTw}, {0xFF00, 0xC800, Mt, 1, "0", "", kTw},
    {0xFFFF, 0x0008, Mt, 1, "", "", kTw}, {0xFFFF, 0x0018, Mt, 1, "", "", kTw}, // clrt, sett
    // the ALU
    {0xF000, 0xE000, Ex, 1, "", "n", 0}, {0xFF00, 0xC700, Ex, 1, "", "0", 0},
    {0xF00F, 0x6008, Ex, 1, "nm", "n", 0}, {0xF00F, 0x6009, Ex, 1, "nm", "n", 0}, // swap (waits for Rn too, as measured)
    {0xF00F, 0x200D, Ex, 1, "nm", "n", 0}, {0xF00F, 0x300C, Ex, 1, "nm", "n", 0}, {0xF000, 0x7000, Ex, 1, "n", "n", 0},
    {0xF00F, 0x600E, Ex, 1, "m", "n", 0}, {0xF00F, 0x600F, Ex, 1, "m", "n", 0}, {0xF00F, 0x600C, Ex, 1, "m", "n", 0},
    {0xF00F, 0x600D, Ex, 1, "m", "n", 0}, {0xF00F, 0x600B, Ex, 1, "m", "n", 0}, {0xF00F, 0x3008, Ex, 1, "nm", "n", 0},
    {0xF00F, 0x2009, Ex, 1, "nm", "n", 0}, {0xFF00, 0xC900, Ex, 1, "0", "0", 0}, {0xF00F, 0x6007, Ex, 1, "m", "n", 0},
    {0xF00F, 0x200B, Ex, 1, "nm", "n", 0}, {0xFF00, 0xCB00, Ex, 1, "0", "0", 0}, {0xF00F, 0x200A, Ex, 1, "nm", "n", 0},
    {0xFF00, 0xCA00, Ex, 1, "0", "0", 0}, {0xF0FF, 0x4008, Ex, 1, "n", "n", 0}, {0xF0FF, 0x4009, Ex, 1, "n", "n", 0},
    {0xF0FF, 0x4018, Ex, 1, "n", "n", 0}, {0xF0FF, 0x4019, Ex, 1, "n", "n", 0}, {0xF0FF, 0x4028, Ex, 1, "n", "n", 0},
    {0xF0FF, 0x4029, Ex, 1, "n", "n", 0}, {0xF00F, 0x400C, Ex, 1, "nm", "n", kShift}, {0xF00F, 0x400D, Ex, 1, "nm", "n", kShift},
    {0xF0FF, 0x0029, Ex, 1, "", "n", kReadsT}, {0xF00F, 0x300F, Ex, 1, "nm", "n", kTw}, {0xF00F, 0x300B, Ex, 1, "nm", "n", kTw},
    {0xF00F, 0x2007, Ex, 1, "nm", "", kTw}, {0xFFFF, 0x0019, Ex, 1, "", "", kTw}, {0xF0FF, 0x4010, Ex, 1, "n", "n", kTw},
    {0xF0FF, 0x4004, Ex, 1, "n", "n", kTw}, {0xF0FF, 0x4005, Ex, 1, "n", "n", kTw}, {0xF0FF, 0x4020, Ex, 1, "n", "n", kTw},
    {0xF0FF, 0x4021, Ex, 1, "n", "n", kTw}, {0xF0FF, 0x4000, Ex, 1, "n", "n", kTw}, {0xF0FF, 0x4001, Ex, 1, "n", "n", kTw},
    {0xF00F, 0x300E, Ex, 1, "nm", "n", kTw | kReadsT}, {0xF00F, 0x300A, Ex, 1, "nm", "n", kTw | kReadsT},
    {0xF00F, 0x600A, Ex, 1, "m", "n", kTw | kReadsT}, {0xF00F, 0x3004, Ex, 1, "nm", "n", kTw | kReadsT},
    {0xF0FF, 0x4024, Ex, 1, "n", "n", kTw | kReadsT}, {0xF0FF, 0x4025, Ex, 1, "n", "n", kTw | kReadsT},
    // loads
    {0xF000, 0x9000, Ls, 1, "", "N", kMemory}, {0xF000, 0xD000, Ls, 1, "", "N", kMemory},
    {0xF00F, 0x6000, Ls, 1, "m", "N", kMemory}, {0xF00F, 0x6001, Ls, 1, "m", "N", kMemory}, {0xF00F, 0x6002, Ls, 1, "m", "N", kMemory},
    {0xF00F, 0x6004, Ls, 1, "m", "N*", kMemory}, {0xF00F, 0x6005, Ls, 1, "m", "N*", kMemory}, {0xF00F, 0x6006, Ls, 1, "m", "N*", kMemory},
    {0xFF00, 0x8400, Ls, 1, "m", "Z", kMemory}, {0xFF00, 0x8500, Ls, 1, "m", "Z", kMemory}, {0xF000, 0x5000, Ls, 1, "m", "N", kMemory},
    {0xF00F, 0x000C, Ls, 1, "m0", "N", kMemory}, {0xF00F, 0x000D, Ls, 1, "m0", "N", kMemory}, {0xF00F, 0x000E, Ls, 1, "m0", "N", kMemory},
    {0xFF00, 0xC400, Ls, 1, "", "Z", kMemory | kSystemR}, {0xFF00, 0xC500, Ls, 1, "", "Z", kMemory | kSystemR},
    {0xFF00, 0xC600, Ls, 1, "", "Z", kMemory | kSystemR},
    // stores
    {0xFF00, 0xC000, Ls, 1, "0", "", kMemory | kSystemR}, {0xFF00, 0xC100, Ls, 1, "0", "", kMemory | kSystemR},
    {0xFF00, 0xC200, Ls, 1, "0", "", kMemory | kSystemR},
    {0xF00F, 0x2000, Ls, 1, "nm", "", kMemory}, {0xF00F, 0x2001, Ls, 1, "nm", "", kMemory}, {0xF00F, 0x2002, Ls, 1, "nm", "", kMemory},
    {0xF00F, 0x2004, Ls, 1, "nm", "+", kMemory}, {0xF00F, 0x2005, Ls, 1, "nm", "+", kMemory}, {0xF00F, 0x2006, Ls, 1, "nm", "+", kMemory},
    {0xFF00, 0x8000, Ls, 1, "0m", "", kMemory}, {0xFF00, 0x8100, Ls, 1, "0m", "", kMemory}, {0xF000, 0x1000, Ls, 1, "nm", "", kMemory},
    {0xF00F, 0x0004, Ls, 1, "nm0", "", kMemory}, {0xF00F, 0x0005, Ls, 1, "nm0", "", kMemory}, {0xF00F, 0x0006, Ls, 1, "nm0", "", kMemory},
    {0xF0FF, 0x0083, Ls, 1, "n", "", kMemory}, {0xF0FF, 0x00C3, Ls, 1, "n0", "", kMemory}, // pref, movca.l
    {0xF0FF, 0x0093, Ls, 1, "n", "", kMemory | kFreeze2}, {0xF0FF, 0x00A3, Ls, 1, "n", "", kMemory | kFreeze2},
    {0xF0FF, 0x00B3, Ls, 1, "n", "", kMemory | kWriteBack},
    {0xFF00, 0xCC00, Co, 3, "0", "", kMemory | kSystemR | kTw}, {0xFF00, 0xCD00, Co, 4, "0", "", kMemory | kSystemR},
    {0xFF00, 0xCE00, Co, 4, "0", "", kMemory | kSystemR}, {0xFF00, 0xCF00, Co, 4, "0", "", kMemory | kSystemR},
    {0xF0FF, 0x401B, Co, 5, "n", "", kMemory | kTw}, // tas.b (the bus's part is counted with the access)
    // branches
    {0xFF00, 0x8900, Br, 1, "", "", kRelative | kReadsT}, {0xFF00, 0x8B00, Br, 1, "", "", kRelative | kReadsT},
    {0xFF00, 0x8D00, Br, 1, "", "", kRelative | kDelayed | kReadsT}, {0xFF00, 0x8F00, Br, 1, "", "", kRelative | kDelayed | kReadsT},
    {0xF000, 0xA000, Br, 1, "", "", kRelative | kDelayed}, {0xF000, 0xB000, Br, 1, "", "", kRelative | kDelayed | kSystemW},
    {0xF0FF, 0x402B, Co, 2, "n", "", kRegisterJump | kDelayed}, {0xF0FF, 0x0023, Co, 2, "n", "", kRegisterJump | kDelayed},
    {0xF0FF, 0x400B, Co, 2, "n", "", kRegisterJump | kDelayed | kSystemW}, {0xF0FF, 0x0003, Co, 2, "n", "", kRegisterJump | kDelayed | kSystemW},
    {0xFFFF, 0x000B, Co, 2, "", "", kRegisterJump | kDelayed | kSystemR},
    {0xFFFF, 0x002B, Co, 5, "", "", kRegisterJump | kDelayed | kSystemR | kWritesT},
    // control registers
    {0xFFFF, 0x0048, Co, 1, "", "", kSystemW | kSystemR | kFlags}, {0xFFFF, 0x0058, Co, 1, "", "", kSystemW | kSystemR | kFlags},
    {0xF0FF, 0x400E, Co, 4, "nm", "", kRefetch | kWritesT}, {0xF0FF, 0x4007, Co, 4, "n", "+", kMemory | kRefetch | kWritesT},
    {0xF0FF, 0x401E, Co, 3, "nm", "", kSystemW}, {0xF0FF, 0x4017, Co, 3, "n", "+", kMemory | kSystemW},
    {0xF0FF, 0x402E, Co, 1, "n", "", kSystemW}, {0xF0FF, 0x403E, Co, 1, "n", "", kSystemW}, {0xF0FF, 0x404E, Co, 1, "n", "", kSystemW},
    {0xF0FF, 0x40FA, Co, 1, "n", "", kSystemW}, {0xF08F, 0x408E, Co, 1, "n", "", kSystemW},
    {0xF0FF, 0x4027, Co, 1, "n", "+", kMemory | kSystemW}, {0xF0FF, 0x4037, Co, 1, "n", "+", kMemory | kSystemW},
    {0xF0FF, 0x4047, Co, 1, "n", "+", kMemory | kSystemW}, {0xF0FF, 0x40F6, Co, 1, "n", "+", kMemory | kSystemW},
    {0xF08F, 0x4087, Co, 1, "n", "+", kMemory | kSystemW},
    {0xF0FF, 0x402A, Co, 2, "n", "", kSystemW}, {0xF0FF, 0x4026, Co, 2, "n", "+", kMemory | kSystemW},
    {0xF0FF, 0x0002, Co, 2, "", "2", kSystemR | kStcSr},
    {0xF0FF, 0x0012, Co, 2, "", "2", kSystemR}, {0xF0FF, 0x0022, Co, 2, "", "2", kSystemR}, {0xF0FF, 0x0032, Co, 2, "", "2", kSystemR},
    {0xF0FF, 0x0042, Co, 2, "", "2", kSystemR}, {0xF0FF, 0x00FA, Co, 2, "", "2", kSystemR}, {0xF08F, 0x0082, Co, 2, "", "2", kSystemR},
    {0xF0FF, 0x002A, Co, 2, "", "2", kSystemR}, {0xF0FF, 0x003A, Co, 3, "", "2", kSystemR},
    {0xF0FF, 0x4003, Co, 2, "n", "+", kSystemR | kStcSr}, {0xF0FF, 0x4013, Co, 2, "n", "+", kSystemR}, {0xF0FF, 0x4023, Co, 2, "n", "+", kSystemR},
    {0xF0FF, 0x4033, Co, 2, "n", "+", kSystemR}, {0xF0FF, 0x4043, Co, 2, "n", "+", kSystemR}, {0xF0FF, 0x40F2, Co, 2, "n", "+", kSystemR},
    {0xF08F, 0x4083, Co, 2, "n", "+", kSystemR}, {0xF0FF, 0x4022, Co, 2, "n", "+", kSystemR}, {0xF0FF, 0x4032, Co, 3, "n", "+", kSystemR},
    {0xFFFF, 0x0038, Co, 1, "", "", kMemory | kFreeze2}, // ldtlb
    // the multiplier
    {0xF00F, 0x0007, Co, 2, "nm", "", kArray | kMacW6}, {0xF00F, 0x200F, Co, 2, "nm", "", kArray | kMacW6},
    {0xF00F, 0x200E, Co, 2, "nm", "", kArray | kMacW6}, {0xF00F, 0x300D, Co, 2, "nm", "", kArray | kMacW6},
    {0xF00F, 0x3005, Co, 2, "nm", "", kArray | kMacW6}, {0xF00F, 0x000F, Co, 2, "nm", "+*", kMemory | kArray | kMacW6},
    {0xF00F, 0x400F, Co, 2, "nm", "+*", kMemory | kArray | kMacW6}, {0xFFFF, 0x0028, Co, 1, "", "", kArray | kMacW5},
    {0xF0FF, 0x400A, Co, 1, "n", "", kArray | kMacW5}, {0xF0FF, 0x401A, Co, 1, "n", "", kArray | kMacW5},
    {0xF0FF, 0x4006, Co, 1, "n", "+", kMemory | kArray | kMacW5}, {0xF0FF, 0x4016, Co, 1, "n", "+", kMemory | kArray | kMacW5},
    {0xF0FF, 0x000A, Co, 1, "", "3", kMacR}, {0xF0FF, 0x001A, Co, 1, "", "3", kMacR},
    {0xF0FF, 0x4002, Co, 1, "n", "+", kMemory | kMacStore}, {0xF0FF, 0x4012, Co, 1, "n", "+", kMemory | kMacStore},
    // FPUL and FPSCR (FPUL itself below)
    {0xF0FF, 0x405A, Ls, 1, "n", "", 0}, {0xF0FF, 0x4056, Co, 1, "n", "+", kMemory}, {0xF0FF, 0x005A, Ls, 1, "", "3", 0},
    {0xF0FF, 0x4052, Co, 1, "n", "+", kMemory},
    {0xF0FF, 0x406A, Co, 1, "n", "", kFpu | kFpscrR | kFpscrW}, {0xF0FF, 0x4066, Co, 1, "n", "+", kMemory | kFpu | kFpscrR | kFpscrW},
    {0xF0FF, 0x006A, Co, 1, "", "3", kFpu | kFpscrR}, {0xF0FF, 0x4062, Co, 1, "n", "+", kMemory | kFpu | kFpscrR},
    // trapa (and what comes of it), sleep
    {0xFF00, 0xC300, Co, 6, "", "", kRefetch}, {0xFFFF, 0x001B, Co, 4, "", "", 0},
};

// When a result can be had, in cycles from its instruction's issue, by who wants it: an FPU operation or move (`rd`), a
// store (`st`), an operation that reads the register file (`rf`: vectors, doubles), and a later write of it (`wr`)
struct Ready {
    uint8_t rd, st, rf, wr;
};

// One instruction, worked out for where it stands (its registers, the mode)
struct Work {
    Group group = Co;
    uint8_t cycles = 1;
    uint32_t flags = 0;
    uint16_t reads = 0;
    uint8_t writes[16] = {};  // per register: 0 not written, else when it can be read, plus 1
    bool integerLoad = false;
    // The FPU's side. FP registers by what the code calls them: FR0-15, then XF0-15
    uint32_t fpReads = 0, fpStores = 0, fpWrites = 0;
    bool fromFile = false;
    Ready fp[4] = {};
    uint8_t width = 1;
    bool arithmetic = false, transfer = false;
    uint8_t setArray = 0, setFe = 0, setDivide = 0, fpscrAfter = 0;
    bool doubleSources = false; // (read a cycle late: a write of them waits)
    bool ftrv = false, frchg = false, fschg = false;
    enum : uint8_t { None, Direct, File, Store, Sts } fpulRead = None;
    bool fpulWrite = false;
    Ready fpul = {};
    uint8_t fpulSts = 0;
};

uint32_t Pair(unsigned n) {
    return 3u << (n & ~1u);
}

void Fpu(uint16_t op, bool sz, bool pr, Work &w) {
    const unsigned n = (op >> 8) & 15, m = (op >> 4) & 15;
    constexpr Ready kMove{0, 0, 3, 0}, kLoad{2, 2, 3, 0}, kSingle{3, 2, 3, 1};
    auto all = [&](Ready r) { std::fill(std::begin(w.fp), std::end(w.fp), r); };
    auto fe = [&](uint32_t reads, uint32_t writes, bool arithmetic) {
        w.group = Fe;
        w.arithmetic = arithmetic;
        w.fpReads = reads;
        w.fpWrites = writes;
        w.fpscrAfter = 4;
        all(kSingle);
    };
    auto twice = [&](uint32_t reads, uint32_t writes) {
        fe(reads, writes, true);
        w.fromFile = true;
        w.width = 2;
        w.setArray = w.setFe = 2;
        w.fpscrAfter = 5;
    };
    w.flags = kFpu;
    w.cycles = 1;
    // (with SZ, moves are of pairs: an odd number is a pair of the back bank)
    auto moved = [&](unsigned r) { return !sz ? 1u << r : (r & 1) ? Pair(r) << 16 : Pair(r); };
    switch (op & 15) {
    case 0: case 1: case 2:
        if (pr) {
            twice(Pair(n) | Pair(m), Pair(n));
            w.fp[0] = w.fp[2] = {8, 7, 8, 6};
            w.fp[1] = w.fp[3] = {7, 7, 7, 6};
            w.doubleSources = true;
            w.setArray = w.setFe = 6;
            w.fpscrAfter = 9;
        } else {
            fe(1u << n | 1u << m, 1u << n, true);
        }
        return;
    case 3:
        if (pr) {
            twice(Pair(n) | Pair(m), Pair(n));
            w.fp[0] = w.fp[2] = {25, 24, 25, 24};
            w.fp[1] = w.fp[3] = {24, 24, 24, 24};
            w.setDivide = 23;
            w.fpscrAfter = 26;
        } else {
            fe(1u << n | 1u << m, 1u << n, true);
            all({12, 11, 12, 11});
            w.setDivide = 10;
            w.fpscrAfter = 13;
        }
        return;
    case 4: case 5:
        if (pr) {
            fe(Pair(n) | Pair(m), 0, true);
            w.group = Co;
            w.cycles = 2;
            w.fromFile = true;
            w.fpscrAfter = 5;
        } else {
            fe(1u << n | 1u << m, 0, true);
        }
        w.flags |= kTw;
        return;
    case 6: case 7: case 8: case 9: case 10: case 11: case 12: {
        w.group = Ls;
        w.transfer = true;
        w.width = sz ? 2 : 1;
        const unsigned kind = op & 15;
        if (kind == 12) {
            w.fpReads = moved(m);
            w.fpWrites = moved(n);
            all(kMove);
            return;
        }
        w.flags |= kMemory;
        const bool store = kind == 7 || kind == 10 || kind == 11;
        const unsigned address = store ? n : m;
        w.reads |= 1u << address;
        if (kind == 6 || kind == 7) {
            w.reads |= 1;
        }
        if (kind == 9 || kind == 11) {
            w.writes[address] = 2;
        }
        if (store) {
            w.fpStores = moved(m);
        } else {
            w.fpWrites = moved(n);
            all(kLoad);
        }
        return;
    }
    case 14:
        fe(1u << n | 1u << m | 1u, 1u << n, true);
        return;
    case 13:
        break;
    default:
        w = Work{};
        return;
    }
    const uint32_t own = pr ? Pair(n) : 1u << n;
    switch (m) {
    case 0: // fsts
        w.group = Ls;
        w.transfer = true;
        w.fpulRead = Work::Direct;
        w.fpWrites = 1u << n;
        all(kMove);
        return;
    case 1: // flds
        w.group = Ls;
        w.transfer = true;
        w.fpReads = 1u << n;
        w.fpulWrite = true;
        w.fpul = {0, 0, 3, 0};
        return;
    case 2: // float
        if (pr) {
            twice(0, own);
            w.fp[0] = w.fp[2] = {4, 3, 4, 2};
            w.fp[1] = w.fp[3] = {3, 3, 3, 2};
            w.fpulRead = Work::File;
        } else {
            fe(0, own, true);
            w.fpulRead = Work::Direct;
        }
        return;
    case 3: // ftrc
        if (pr) {
            twice(own, 0);
            w.fpul = {4, 3, 4, 2};
            w.fpulSts = 3;
        } else {
            fe(own, 0, true);
            w.fpul = {3, 2, 3, 1};
            w.fpulSts = 1;
        }
        w.fpulWrite = true;
        return;
    case 4: case 5: // fneg, fabs
        w.group = Ls;
        w.transfer = true;
        w.fpReads = w.fpWrites = own;
        all(kMove);
        return;
    case 6: // fsqrt
        if (pr) {
            twice(own, own);
            w.fp[0] = w.fp[2] = {24, 23, 24, 23};
            w.fp[1] = w.fp[3] = {23, 23, 23, 23};
            w.setDivide = 22;
            w.fpscrAfter = 25;
        } else {
            fe(own, own, true);
            all({11, 10, 11, 10});
            w.setDivide = 9;
            w.fpscrAfter = 12;
        }
        return;
    case 7: // fsrra
        fe(1u << n, 1u << n, false);
        w.flags |= kArray;
        w.fromFile = true;
        all({6, 5, 6, 4});
        w.setArray = 3;
        w.setFe = 4;
        w.fpscrAfter = 7;
        return;
    case 8: case 9: // fldi0, fldi1
        w.group = Ls;
        w.transfer = true;
        w.fpWrites = 1u << n;
        all(kMove);
        return;
    case 10: // fcnvsd
        twice(0, Pair(n));
        w.fp[0] = w.fp[2] = {4, 3, 4, 2};
        w.fp[1] = w.fp[3] = {3, 3, 3, 2};
        w.fpulRead = Work::File;
        return;
    case 11: // fcnvds
        twice(Pair(n), 0);
        w.fpulWrite = true;
        w.fpul = {4, 3, 4, 2};
        w.fpulSts = 3;
        return;
    case 14: // fipr
        fe(0xFu << (n & 12) | 0xFu << ((n & 3) * 4), 8u << (n & 12), false);
        w.flags |= kArray;
        w.fromFile = true;
        all({4, 3, 4, 2});
        w.setArray = 1;
        w.setFe = 2;
        w.fpscrAfter = 5;
        return;
    default:
        break;
    }
    if (op == 0xFBFD || op == 0xF3FD) { // frchg, fschg
        fe(0, 0, false);
        w.flags |= kArray;
        w.frchg = op == 0xFBFD;
        w.fschg = op == 0xF3FD;
        return;
    }
    if ((n & 3) == 1) { // ftrv
        fe(0xFu << (n & 12) | 0xFFFF0000u, 0xFu << (n & 12), false);
        w.flags |= kArray;
        w.fromFile = true;
        w.width = 4;
        w.ftrv = true;
        // (the third and fourth can be written again at once; the first two when the last pass is under way)
        w.fp[0] = {4, 3, 4, 5};
        w.fp[1] = {5, 4, 5, 5};
        w.fp[2] = {6, 5, 6, 0};
        w.fp[3] = {7, 6, 7, 0};
        w.setArray = 4;
        w.setFe = 5;
        w.fpscrAfter = 8;
        return;
    }
    if (!(n & 1)) { // fsca
        fe(0, Pair(n), false);
        w.flags |= kArray;
        w.fromFile = true;
        w.fpulRead = Work::File;
        w.width = 2;
        w.fp[0] = w.fp[2] = {6, 5, 6, 5};
        w.fp[1] = w.fp[3] = {7, 6, 7, 5};
        w.setArray = 4;
        w.setFe = 5;
        w.fpscrAfter = 8;
        return;
    }
    w = Work{};
}

// (which form each opcode is, plus one; built once)
const uint8_t *FormTable() {
    static const uint8_t *table = [] {
        static uint8_t t[0x10000];
        for (uint32_t op = 0; op < 0xF000; op++) {
            for (unsigned i = 0; i < sizeof(kForms) / sizeof(kForms[0]); i++) {
                if ((op & kForms[i].mask) == kForms[i].match) {
                    t[op] = static_cast<uint8_t>(i + 1);
                    break;
                }
            }
        }
        return t;
    }();
    return table;
}

Work Read(uint16_t op, bool sz, bool pr) {
    Work w;
    if (op >= 0xF000) {
        Fpu(op, sz, pr, w);
        return w;
    }
    const uint8_t which = FormTable()[op];
    if (!which) {
        return w;
    }
    const Form &f = kForms[which - 1];
    const unsigned n = (op >> 8) & 15, m = (op >> 4) & 15;
    w.group = f.group;
    w.cycles = f.cycles;
    w.flags = f.flags;
    for (const char *r = f.reads; *r; r++) {
        w.reads |= static_cast<uint16_t>(1u << (*r == 'n' ? n : *r == 'm' ? m : 0));
    }
    auto write = [&](unsigned r, unsigned after) { w.writes[r] = static_cast<uint8_t>(std::max<unsigned>(w.writes[r], after + 1)); };
    for (const char *r = f.writes; *r; r++) {
        switch (*r) {
        case 'c': write(n, 0); break;
        case 'n': case '+': write(n, 1); break;
        case '*': write(m, 1); break;
        case '0': write(0, 1); break;
        case 'N': write(n, 2); w.integerLoad = true; break;
        case 'Z': write(0, 2); w.integerLoad = true; break;
        case '2': write(n, f.cycles); break;
        case '3': write(n, 3); break;
        }
    }
    switch (op & 0xF0FF) {
    case 0x405A: // lds Rn,fpul
        w.fpulWrite = true;
        w.fpul = {1, 0, 3, 0};
        break;
    case 0x4056: // lds.l
        w.fpulWrite = true;
        w.fpul = {2, 2, 3, 0};
        w.fpulSts = 2;
        break;
    case 0x005A: w.fpulRead = Work::Sts; break;
    case 0x4052: w.fpulRead = Work::Store; break;
    }
    return w;
}

// --- The pipeline: when each thing can be had ---

struct Pipe {
    int r[16] = {};
    int t = 0, srFlags = 0, system = 0;
    int loads[2] = {-9, -9}; // (the last two integer loads)
    int rd[32] = {}, st[32] = {}, rf[32] = {}, wr[32] = {};
    int uRd = 0, uSt = 0, uRf = 0, uWr = 0, uSts = 0;
    int mode = 0, status = 0;
    int multiplier = 0; // (when it is free: a reader or the FPU can go a little before)
    int array = 0, arithmetic = 0, divide = 0, quietFrom = -9, quietTo = -9;
    int vectorLock = 0;
    unsigned vectorGroup = 0;

    // The first cycle from `now` in which the instruction can go (`follower`: as the second of a pair)
    int Earliest(const Work &w, int now, bool follower) const {
        int at = now;
        auto wait = [&](int until) { at = std::max(at, until); };
        for (unsigned bits = w.reads; bits; bits &= bits - 1) {
            wait(r[__builtin_ctz(bits)]);
        }
        if (w.flags & kReadsT) {
            wait(t);
        }
        if ((w.flags & kSystemR) && !follower) {
            wait(system);
        }
        if (w.flags & kStcSr) {
            wait(srFlags);
        }
        for (uint32_t bits = w.fpReads; bits; bits &= bits - 1) {
            const int i = __builtin_ctz(bits);
            wait(w.fromFile ? rf[i] : rd[i]);
        }
        for (uint32_t bits = w.fpStores; bits; bits &= bits - 1) {
            wait(st[__builtin_ctz(bits)]);
        }
        for (uint32_t bits = w.fpWrites; bits; bits &= bits - 1) {
            wait(wr[__builtin_ctz(bits)]);
        }
        switch (w.fpulRead) {
        case Work::Direct: wait(uRd); break;
        case Work::File: wait(uRf); break;
        case Work::Store: wait(uSt); break;
        case Work::Sts: wait(uSts); break;
        default: break;
        }
        if (w.fpulWrite) {
            wait(uWr);
        }
        const bool fe = w.group == Fe || w.arithmetic;
        if (w.flags & kFpu) {
            wait(mode);
        }
        if (w.flags & kFpscrR) {
            wait(status);
        }
        if ((w.flags & kMacR) || fe) {
            wait(multiplier - 2);
        }
        if (w.flags & kMacStore) {
            wait(multiplier - 1);
        }
        if (w.flags & kArray) {
            wait(array);
        }
        if (w.arithmetic) {
            wait(arithmetic);
        }
        if (w.setDivide) {
            wait(divide);
        }
        if (w.transfer) {
            const uint32_t group = 0x000F000Fu << (vectorGroup * 4);
            if ((w.fpReads | w.fpStores | w.fpWrites) & group) {
                wait(vectorLock);
            }
        }
        if (fe && at >= quietFrom && at <= quietTo) {
            at = quietTo + 1;
        }
        if (w.flags & kShift) {
            while (at == loads[0] + 2 || at == loads[1] + 2) {
                at++;
            }
        }
        return at;
    }

    void Issue(uint16_t op, const Work &w, int at) {
        auto later = [](int &v, int until) { v = std::max(v, until); };
        for (int i = 0; i < 16; i++) {
            if (w.writes[i]) {
                later(r[i], at + w.writes[i] - 1);
            }
        }
        if (w.integerLoad) {
            loads[1] = loads[0];
            loads[0] = at;
        }
        if (w.flags & kWritesT) {
            later(t, at + w.cycles + ((w.flags & kFpu) ? 1 : 0));
        }
        if (w.flags & kFlags) {
            later(srFlags, at + w.cycles + 2);
        }
        if (w.flags & kSystemW) {
            later(system, at + 3);
        }
        if (w.flags & kMacW6) {
            later(multiplier, at + 6);
        }
        if (w.flags & kMacW5) {
            later(multiplier, at + 5);
        }
        if (w.flags & kFpscrW) {
            later(mode, at + 4);
        }
        for (uint32_t bits = w.fpWrites; bits; bits &= bits - 1) {
            const int i = __builtin_ctz(bits);
            const Ready &f = w.fp[i % w.width];
            later(rd[i], at + f.rd);
            later(st[i], at + f.st);
            later(rf[i], at + f.rf);
            later(wr[i], at + f.wr);
        }
        if (w.doubleSources) {
            for (uint32_t bits = w.fpReads; bits; bits &= bits - 1) {
                later(wr[__builtin_ctz(bits)], at + 2);
            }
        }
        if (w.fpulWrite) {
            later(uRd, at + w.fpul.rd);
            later(uSt, at + w.fpul.st);
            later(uRf, at + w.fpul.rf);
            later(uWr, at + w.fpul.wr);
            later(uSts, at + w.fpulSts);
        }
        if (w.fpscrAfter) {
            later(status, at + w.fpscrAfter);
        }
        if (w.setArray) {
            later(array, at + w.setArray);
        }
        if (w.setFe) {
            later(arithmetic, at + w.setFe);
        }
        if (w.setDivide) {
            later(divide, at + w.setDivide);
            quietTo = at + w.setDivide - 1;
            quietFrom = quietTo - (w.width == 2 ? 1 : 0);
        }
        if (w.ftrv) {
            vectorLock = at + 5;
            vectorGroup = (op >> 10) & 3;
        }
        if (w.frchg) {
            for (int *bank : {rd, st, rf, wr}) {
                std::swap_ranges(bank, bank + 16, bank + 16);
            }
        }
        if (w.frchg || w.fschg) {
            later(mode, at + 1);
        }
    }
};

// Whether the second can go in the first's cycle, what each waits for apart
bool Together(uint16_t firstOp, const Work &a, uint16_t secondOp, const Work &b, bool firstTaken) {
    if (a.cycles != 1 || b.cycles != 1 || a.group == Co || b.group == Co) {
        return false;
    }
    const bool easyA = a.group == Mt || a.group == Br, easyB = b.group == Mt || b.group == Br;
    if (!easyA && !easyB && a.group == b.group) {
        return false;
    }
    if (a.group == Br && b.group == Br) {
        return false;
    }
    if (a.group == Br && firstTaken && !(a.flags & kDelayed)) {
        return false;
    }
    if (a.ftrv && (b.fpWrites & 0xFFFF0000u)) {
        return false;
    }
    if (a.transfer && !a.fpStores && b.ftrv && ((firstOp ^ secondOp) & 0x0C00) == 0) {
        return false;
    }
    return true;
}

} // namespace

BlockTime TimeBlock(const uint8_t *code, unsigned count, uint32_t address, BlockEntry entry, bool taken, bool sz, bool pr) {
    Pipe pipe;
    int now = 0;       // the next cycle in which an instruction can go first
    int frozen = 0;    // (cycles in which everything stood still)
    int writeBack = -9;
    uint16_t leadOp = 0;
    Work lead;
    int leadAt = -1;   // (an instruction alone in its cycle so far, which the next may join)
    bool open = entry == BlockEntry::Open;
    if (open) {
        leadOp = 0x8900;
        lead = Read(leadOp, sz, pr);
        leadAt = 0;
        now = 1;
    }
    int next = 0, redirect = -1;
    BlockEntry how = BlockEntry::On;
    for (unsigned i = 0; i < count; i++) {
        uint16_t op;
        std::memcpy(&op, code + 2 * i, 2);
        const Work w = Read(op, sz, pr);
        const bool branch = w.flags & (kRelative | kRegisterJump);
        if (redirect < 0 && i + 1 == count && i && !taken) {
            // (the delay slot of a branch not taken is the next block's)
            uint16_t before;
            std::memcpy(&before, code + 2 * (i - 1), 2);
            if ((before & 0xFD00) == 0x8D00) {
                break;
            }
        }
        // Fetched a word (two instructions) a cycle from where a jump lands
        const int fetched = entry == BlockEntry::Jump ? static_cast<int>(((address + 2 * i) >> 2) - (address >> 2)) : 0;
        int at = -1;
        bool follows = false;
        if (leadAt >= 0 && fetched <= leadAt && Together(leadOp, lead, op, w, taken && i > 0) && pipe.Earliest(w, leadAt, true) == leadAt) {
            at = leadAt;
            follows = true;
        } else {
            at = pipe.Earliest(w, std::max(now, fetched), false);
        }
        pipe.Issue(op, w, at);
        if ((w.flags & kMemory) && at == writeBack + 1) {
            frozen++;
        }
        if (w.flags & kWriteBack) {
            writeBack = at;
        }
        if (w.flags & kFreeze2) {
            frozen += 2;
        }
        now = std::max(now, at + w.cycles);
        if (follows) {
            leadAt = -1;
        } else {
            leadAt = w.cycles == 1 && w.group != Co ? at : -1;
            leadOp = op;
            lead = w;
        }
        if (w.fschg) {
            sz = !sz;
        }
        if (branch && (taken || !(w.flags & kReadsT))) {
            redirect = at + w.cycles - 1;
        }
        if (w.flags & kRefetch) {
            now++;
            how = BlockEntry::Jump;
        }
    }
    if (redirect >= 0) {
        // (where it goes is fetched the cycle after the branch is known, and goes the cycle after that)
        next = std::max(redirect + 2, now);
        how = BlockEntry::Jump;
    } else if (how == BlockEntry::On && leadAt >= 0 && lead.group == Br) {
        next = leadAt;
        how = BlockEntry::Open;
    } else {
        next = now;
    }
    return {static_cast<uint16_t>(std::max(next, 0) + frozen), how};
}

} // namespace naomicomp
