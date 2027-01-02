// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
#include "sh4.h"
#include "sh4_ops.h"

#include "../runtime/state.h"

#include <algorithm>
#include <cfenv>
#include <cstdio>
#include <cstdlib>

namespace naomicomp {

OpFn SH4::s_ops[0x10000];
uint8 SH4::s_cycles[0x10000];

namespace {
    struct Pattern {
        uint16 mask, match;
        OpFn fn;
        uint8 cycles;
    };
    using namespace ops;
    // Every SH-4 instruction, by the bits that identify it (the fixed parts of the opcode)
    const Pattern kPatterns[] = {
        // 0000
        // (0x0000 is in no manual, but games have it run: Psyvariar 2's compiler left it after a jmp, in a routine the
        // game calls all the time, so the CPU goes past it as it does past a nop)
        {0xFFFF, 0x0000, NOP, 1},
        {0xF0FF, 0x0002, STC_SR, 2}, {0xF0FF, 0x0012, STC_GBR, 2}, {0xF0FF, 0x0022, STC_VBR, 2},
        {0xF0FF, 0x0032, STC_SSR, 2}, {0xF0FF, 0x0042, STC_SPC, 2}, {0xF08F, 0x0082, STC_BANK, 2},
        {0xF0FF, 0x003A, STC_SGR, 3}, {0xF0FF, 0x00FA, STC_DBR, 2}, {0xF0FF, 0x0003, BSRF, 2},
        {0xF0FF, 0x0023, BRAF, 2}, {0xF0FF, 0x0083, PREF, 1}, {0xF0FF, 0x0093, OCB, 1}, {0xF0FF, 0x00A3, OCB, 1},
        {0xF0FF, 0x00B3, OCB, 1}, {0xF0FF, 0x00C3, MOVCAL, 1}, {0xF00F, 0x0004, MOVB_S0, 1},
        {0xF00F, 0x0005, MOVW_S0, 1}, {0xF00F, 0x0006, MOVL_S0, 1}, {0xF00F, 0x0007, MULL, 2},
        {0xFFFF, 0x0008, CLRT, 1}, {0xFFFF, 0x0018, SETT, 1}, {0xFFFF, 0x0028, CLRMAC, 1},
        {0xFFFF, 0x0038, LDTLB, 1}, {0xFFFF, 0x0048, CLRS, 1}, {0xFFFF, 0x0058, SETS, 1}, {0xFFFF, 0x0009, NOP, 1},
        {0xFFFF, 0x0019, DIV0U, 1}, {0xF0FF, 0x0029, MOVT, 1}, {0xF0FF, 0x000A, STS_MACH, 1},
        {0xF0FF, 0x001A, STS_MACL, 1}, {0xF0FF, 0x002A, STS_PR, 2}, {0xF0FF, 0x005A, STS_FPUL, 1},
        {0xF0FF, 0x006A, STS_FPSCR, 1}, {0xFFFF, 0x000B, RTS, 2}, {0xFFFF, 0x001B, SLEEP, 4},
        {0xFFFF, 0x002B, RTE, 5}, {0xF00F, 0x000C, MOVB_L0, 1}, {0xF00F, 0x000D, MOVW_L0, 1},
        {0xF00F, 0x000E, MOVL_L0, 1}, {0xF00F, 0x000F, MACL, 2},
        // 0001, 0101
        {0xF000, 0x1000, MOVL_S4, 1}, {0xF000, 0x5000, MOVL_L4, 1},
        // 0010
        {0xF00F, 0x2000, MOVB_S, 1}, {0xF00F, 0x2001, MOVW_S, 1}, {0xF00F, 0x2002, MOVL_S, 1},
        {0xF00F, 0x2004, MOVB_M, 1}, {0xF00F, 0x2005, MOVW_M, 1}, {0xF00F, 0x2006, MOVL_M, 1},
        {0xF00F, 0x2007, DIV0S, 1}, {0xF00F, 0x2008, TST, 1}, {0xF00F, 0x2009, AND, 1}, {0xF00F, 0x200A, XOR, 1},
        {0xF00F, 0x200B, OR, 1}, {0xF00F, 0x200C, CMPSTR, 1}, {0xF00F, 0x200D, XTRCT, 1},
        {0xF00F, 0x200E, MULUW, 2}, {0xF00F, 0x200F, MULSW, 2},
        // 0011
        {0xF00F, 0x3000, CMPEQ, 1}, {0xF00F, 0x3002, CMPHS, 1}, {0xF00F, 0x3003, CMPGE, 1},
        {0xF00F, 0x3004, DIV1, 1}, {0xF00F, 0x3005, DMULU, 2}, {0xF00F, 0x3006, CMPHI, 1},
        {0xF00F, 0x3007, CMPGT, 1}, {0xF00F, 0x3008, SUB, 1}, {0xF00F, 0x300A, SUBC, 1}, {0xF00F, 0x300B, SUBV, 1},
        {0xF00F, 0x300C, ADD, 1}, {0xF00F, 0x300D, DMULS, 2}, {0xF00F, 0x300E, ADDC, 1}, {0xF00F, 0x300F, ADDV, 1},
        // 0100
        {0xF0FF, 0x4000, SHLL, 1}, {0xF0FF, 0x4001, SHLR, 1}, {0xF0FF, 0x4002, STSL_MACH, 1},
        {0xF0FF, 0x4003, STCL_SR, 2}, {0xF0FF, 0x4004, ROTL, 1}, {0xF0FF, 0x4005, ROTR, 1},
        {0xF0FF, 0x4006, LDSL_MACH, 1}, {0xF0FF, 0x4007, LDCL_SR, 4}, {0xF0FF, 0x4008, SHLL2, 1},
        {0xF0FF, 0x4009, SHLR2, 1}, {0xF0FF, 0x400A, LDS_MACH, 1}, {0xF0FF, 0x400B, JSR, 2},
        {0xF0FF, 0x400E, LDC_SR, 4}, {0xF0FF, 0x4010, DT, 1}, {0xF0FF, 0x4011, CMPPZ, 1},
        {0xF0FF, 0x4012, STSL_MACL, 1}, {0xF0FF, 0x4013, STCL_GBR, 2}, {0xF0FF, 0x4015, CMPPL, 1},
        {0xF0FF, 0x4016, LDSL_MACL, 1}, {0xF0FF, 0x4017, LDCL_GBR, 3}, {0xF0FF, 0x4018, SHLL8, 1},
        {0xF0FF, 0x4019, SHLR8, 1}, {0xF0FF, 0x401A, LDS_MACL, 1}, {0xF0FF, 0x401B, TASB, 4},
        {0xF0FF, 0x401E, LDC_GBR, 3}, {0xF0FF, 0x4020, SHAL, 1}, {0xF0FF, 0x4021, SHAR, 1},
        {0xF0FF, 0x4022, STSL_PR, 1}, {0xF0FF, 0x4023, STCL_VBR, 2}, {0xF0FF, 0x4024, ROTCL, 1},
        {0xF0FF, 0x4025, ROTCR, 1}, {0xF0FF, 0x4026, LDSL_PR, 2}, {0xF0FF, 0x4027, LDCL_VBR, 1},
        {0xF0FF, 0x4028, SHLL16, 1}, {0xF0FF, 0x4029, SHLR16, 1}, {0xF0FF, 0x402A, LDS_PR, 2},
        {0xF0FF, 0x402B, JMP, 2}, {0xF0FF, 0x402E, LDC_VBR, 1}, {0xF0FF, 0x4032, STCL_SGR, 3},
        {0xF0FF, 0x4033, STCL_SSR, 2}, {0xF0FF, 0x4037, LDCL_SSR, 1}, {0xF0FF, 0x403E, LDC_SSR, 1},
        {0xF0FF, 0x4043, STCL_SPC, 2}, {0xF0FF, 0x4047, LDCL_SPC, 1}, {0xF0FF, 0x404E, LDC_SPC, 1},
        {0xF0FF, 0x4052, STSL_FPUL, 1}, {0xF0FF, 0x4056, LDSL_FPUL, 1}, {0xF0FF, 0x405A, LDS_FPUL, 1},
        {0xF0FF, 0x4062, STSL_FPSCR, 1}, {0xF0FF, 0x4066, LDSL_FPSCR, 1}, {0xF0FF, 0x406A, LDS_FPSCR, 1},
        {0xF0FF, 0x40F2, STCL_DBR, 2}, {0xF0FF, 0x40F6, LDCL_DBR, 1}, {0xF0FF, 0x40FA, LDC_DBR, 1},
        {0xF08F, 0x4083, STCL_BANK, 2}, {0xF08F, 0x4087, LDCL_BANK, 1}, {0xF08F, 0x408E, LDC_BANK, 1},
        {0xF00F, 0x400C, SHAD, 1}, {0xF00F, 0x400D, SHLD, 1}, {0xF00F, 0x400F, MACW, 2},
        // 0110
        {0xF00F, 0x6000, MOVB_L, 1}, {0xF00F, 0x6001, MOVW_L, 1}, {0xF00F, 0x6002, MOVL_L, 1},
        {0xF00F, 0x6003, MOV, 1}, {0xF00F, 0x6004, MOVB_P, 1}, {0xF00F, 0x6005, MOVW_P, 1},
        {0xF00F, 0x6006, MOVL_P, 1}, {0xF00F, 0x6007, NOT, 1}, {0xF00F, 0x6008, SWAPB, 1},
        {0xF00F, 0x6009, SWAPW, 1}, {0xF00F, 0x600A, NEGC, 1}, {0xF00F, 0x600B, NEG, 1},
        {0xF00F, 0x600C, EXTUB, 1}, {0xF00F, 0x600D, EXTUW, 1}, {0xF00F, 0x600E, EXTSB, 1},
        {0xF00F, 0x600F, EXTSW, 1},
        // 0111
        {0xF000, 0x7000, ADD_I, 1},
        // 1000
        {0xFF00, 0x8000, MOVB_S4, 1}, {0xFF00, 0x8100, MOVW_S4, 1}, {0xFF00, 0x8400, MOVB_L4, 1},
        {0xFF00, 0x8500, MOVW_L4, 1}, {0xFF00, 0x8800, CMPEQ_I, 1}, {0xFF00, 0x8900, BT, 1},
        {0xFF00, 0x8B00, BF, 1}, {0xFF00, 0x8D00, BTS, 1}, {0xFF00, 0x8F00, BFS, 1},
        // 1001 - 1110
        {0xF000, 0x9000, MOVW_PC, 1}, {0xF000, 0xA000, BRA, 2}, {0xF000, 0xB000, BSR, 2},
        {0xFF00, 0xC000, MOVB_SG, 1}, {0xFF00, 0xC100, MOVW_SG, 1}, {0xFF00, 0xC200, MOVL_SG, 1},
        {0xFF00, 0xC300, TRAPA, 7}, {0xFF00, 0xC400, MOVB_LG, 1}, {0xFF00, 0xC500, MOVW_LG, 1},
        {0xFF00, 0xC600, MOVL_LG, 1}, {0xFF00, 0xC700, MOVA, 1}, {0xFF00, 0xC800, TST_I, 1},
        {0xFF00, 0xC900, AND_I, 1}, {0xFF00, 0xCA00, XOR_I, 1}, {0xFF00, 0xCB00, OR_I, 1},
        {0xFF00, 0xCC00, TSTB_G, 3}, {0xFF00, 0xCD00, ANDB_G, 3}, {0xFF00, 0xCE00, XORB_G, 3},
        {0xFF00, 0xCF00, ORB_G, 3}, {0xF000, 0xD000, MOVL_PC, 1}, {0xF000, 0xE000, MOV_I, 1},
        // 1111
        {0xF00F, 0xF000, FADD, 1}, {0xF00F, 0xF001, FSUB, 1}, {0xF00F, 0xF002, FMUL, 1}, {0xF00F, 0xF003, FDIV, 10},
        {0xF00F, 0xF004, FCMPEQ, 1}, {0xF00F, 0xF005, FCMPGT, 1}, {0xF00F, 0xF006, FMOV_INDEX_LOAD, 1},
        {0xF00F, 0xF007, FMOV_INDEX_STORE, 1}, {0xF00F, 0xF008, FMOV_LOAD, 1}, {0xF00F, 0xF009, FMOV_RESTORE, 1},
        {0xF00F, 0xF00A, FMOV_STORE, 1}, {0xF00F, 0xF00B, FMOV_SAVE, 1}, {0xF00F, 0xF00C, FMOV, 1},
        {0xF00F, 0xF00E, FMAC, 1}, {0xF0FF, 0xF00D, FSTS, 1}, {0xF0FF, 0xF01D, FLDS, 1}, {0xF0FF, 0xF02D, FLOAT, 1},
        {0xF0FF, 0xF03D, FTRC, 1}, {0xF0FF, 0xF04D, FNEG, 1}, {0xF0FF, 0xF05D, FABS, 1}, {0xF0FF, 0xF06D, FSQRT, 10},
        {0xF0FF, 0xF07D, FSRRA, 1}, {0xF0FF, 0xF08D, FLDI0, 1}, {0xF0FF, 0xF09D, FLDI1, 1},
        {0xF1FF, 0xF0AD, FCNVSD, 1}, {0xF1FF, 0xF0BD, FCNVDS, 1}, {0xF0FF, 0xF0ED, FIPR, 1},
        {0xF3FF, 0xF1FD, FTRV, 4}, {0xF1FF, 0xF0FD, FSCA, 3}, {0xFFFF, 0xFBFD, FRCHG, 1}, {0xFFFF, 0xF3FD, FSCHG, 1},
    };

    bool g_built = [] {
        for (uint32 op = 0; op < 0x10000; op++) {
            SH4::s_ops[op] = ops::ILLEGAL;
            SH4::s_cycles[op] = 1;
            for (const Pattern &p : kPatterns) {
                if ((op & p.mask) == p.match) {
                    SH4::s_ops[op] = p.fn;
                    SH4::s_cycles[op] = p.cycles;
                    break;
                }
            }
        }
        return true;
    }();

    void ApplyRounding(uint32 fpscr) {
        fesetround((fpscr & kFpscrRM) == 1 ? FE_TOWARDZERO : FE_TONEAREST);
    }
} // namespace

namespace ops {
    void ILLEGAL(SH4 &c, uint16 op) {
        static int reported = 0;
        if (reported < 4) { // (counted no further: a game stuck on one comes here for ever)
            reported++;
            fprintf(stderr, "sh4: illegal instruction %04X at %08X\n", op, c.PC);
            c.Report("illegal");
        }
        c.TakeException(c.inSlot ? 0x1A0 : 0x180, c.PC);
        c.branched = true;
    }

    void RunDelaySlot(SH4 &c, uint32 target) {
        const uint32 slot = c.PC + 2;
        const uint16 op = c.Fetch(slot);
        c.PC = slot;
        c.inSlot = true;
        c.branched = false;
        SH4::s_ops[op](c, op);
        c.cycles += SH4::s_cycles[op];
        c.inSlot = false;
        c.PC = target;
        c.branched = true;
    }
} // namespace ops

SH4::SH4() {
    boardTime = getenv("NAOMICOMP_CPU_FIXED") == nullptr;
    (void)g_built;
    if (const char *w = getenv("NAOMICOMP_WATCH")) {
        sscanf(w, "%x-%x", &watchLo, &watchHi);
        watching = watchHi != 0;
    }
    if (const char *list = getenv("NAOMICOMP_BREAK")) {
        for (const char *p = list; *p;) {
            char *end;
            breakpoints.push_back(static_cast<uint32>(strtoul(p, &end, 16)));
            p = *end ? end + 1 : end;
        }
    }
}

void SH4::Watch(uint32 a, uint32 v, unsigned size) {
    const uint32 p = a & 0x1FFFFFFFu;
    if (journal) {
        Written w{a, static_cast<uint8>(size), !IsRam(a), 0, v};
        if (!w.hardware) {
            std::memcpy(&w.old, ram + (a & (kRamSize - size)), size);
        }
        journal->push_back(w);
    }
    if (p >= watchLo && p < watchHi) {
        fprintf(stderr, "watch %08X = %0*X (%u) pc %08X pr %08X\n", a, size * 2, v, size, PC, PR);
    }
}

void SH4::Report(const char *why) const {
    fprintf(stderr, "%s pc %08X pr %08X sr %08X | r0 %08X r1 %08X r2 %08X r3 %08X r4 %08X r5 %08X r6 %08X r7 %08X | r8 %08X r9 %08X r10 %08X r11 %08X r12 %08X r13 %08X r14 %08X r15 %08X | vbr %08X spc %08X expevt %03X tra %03X\n",
            why, PC, PR, GetSR(), R[0], R[1], R[2], R[3], R[4], R[5], R[6], R[7], R[8], R[9], R[10], R[11], R[12], R[13], R[14], R[15], VBR, SPC, EXPEVT, TRA);
}

void SH4::SwapBanks() {
    for (int i = 0; i < 8; i++) {
        std::swap(R[i], bank[i]);
    }
}

void SH4::SetSR(uint32 value) {
    value &= kSrMask;
    const bool oldBank = (sr & kSrMD) && (sr & kSrRB);
    const bool newBank = (value & kSrMD) && (value & kSrRB);
    if (oldBank != newBank) {
        SwapBanks();
    }
    T = value & kSrT;
    sr = value & ~kSrT;
    RecalcInterrupts();
}

void SH4::SetFPSCR(uint32 value) {
    value &= kFpscrMask;
    if ((value ^ FPSCR) & kFpscrFR) {
        std::swap(fr, xf);
    }
    if ((value ^ FPSCR) & kFpscrRM) {
        ApplyRounding(value);
    }
    FPSCR = value;
}

// ---------------------------------------------------------------------------------------------------------
// Interrupts and exceptions

void SH4::RecalcInterrupts() {
    uint32 code = 0, level = 0;
    auto offer = [&](uint32 c, uint32 l) {
        if (l > level) {
            level = l;
            code = c;
        }
    };
    if (irlLevel) {
        offer(irlCode, irlLevel);
    }
    // (timers: underflow flag and its interrupt enabled)
    for (int i = 0; i < 3; i++) {
        if ((tmu[i].TCR & 0x0120) == 0x0120) {
            offer(0x400 + 0x20 * i, (IPRA >> (12 - 4 * i)) & 15);
        }
    }
    pendingCode = code;
    pendingLevel = level;
    interruptReady = level > ((sr & kSrImask) >> 4) && !(sr & kSrBL);
}

void SH4::TakeInterrupt() {
    static const bool count = getenv("NAOMICOMP_COUNT_INTERRUPTS");
    if (count) {
        static uint64_t counts[0x80] = {};
        static bool registered = false;
        if (!registered) {
            registered = true;
            atexit([] {
                for (int i = 0; i < 0x80; i++) {
                    if (counts[i]) {
                        fprintf(stderr, "interrupt %03X: %llu\n", i * 0x20, static_cast<unsigned long long>(counts[i]));
                    }
                }
            });
        }
        counts[(pendingCode >> 5) & 0x7F]++;
    }
    SPC = PC;
    SSR = GetSR();
    SGR = R[15];
    INTEVT = pendingCode;
    SetSR(GetSR() | kSrMD | kSrRB | kSrBL);
    PC = VBR + 0x600;
    blockEntry = BlockEntry::Jump;
    sleeping = false;
    cycles += 5;
}

void SH4::TakeException(uint32 code, uint32 returnPc) {
    if (code == 0x160) {
        TRA = (Fetch(PC) & 0xFF) << 2;
    }
    SPC = returnPc;
    SSR = GetSR();
    SGR = R[15];
    EXPEVT = code;
    SetSR(GetSR() | kSrMD | kSrRB | kSrBL);
    PC = VBR + 0x100;
    blockEntry = BlockEntry::Jump;
}

// ---------------------------------------------------------------------------------------------------------
// Running

void SH4::Step() {
    if (interruptReady) [[unlikely]] {
        TakeInterrupt();
        return;
    }
    const uint16 op = Fetch(PC);
    branched = false;
    s_ops[op](*this, op);
    cycles += s_cycles[op];
    if (!branched) {
        PC += 2;
    }
}

void SH4::Run(uint64 until) {
    ApplyRounding(FPSCR);
    while (cycles < until) {
        const uint64 timer = NextTimerEvent();
        if (cycles >= timer) {
            SyncTimers();
            RecalcInterrupts();
        }
        if (interruptReady) {
            TakeInterrupt();
            continue;
        }
        if (sleeping) {
            cycles = std::min(until, std::max(timer, cycles + 1));
            continue;
        }
        const uint64 stop = std::min(until, timer);
        if (mode != Mode::Interpreter) {
            RunBlocks(stop);
            continue;
        }
        while (cycles < stop && !interruptReady && !sleeping) {
            if (RunNativeCall()) [[unlikely]] {
                continue;
            }
            if (!breakpoints.empty()) [[unlikely]] {
                for (uint32 b : breakpoints) {
                    if ((PC & 0x1FFFFFFFu) == (b & 0x1FFFFFFFu)) {
                        Report("break");
                    }
                }
            }
            const uint16 op = Fetch(PC);
            branched = false;
            s_ops[op](*this, op);
            cycles += s_cycles[op];
            if (!branched) {
                PC += 2;
            }
        }
    }
    fesetround(FE_TONEAREST);
}

// ---------------------------------------------------------------------------------------------------------
// Timers: TCNT counts down at the peripheral clock (a quarter of the CPU's) divided by 4, 16, 64, 256 or 1024

namespace {
    uint64 TimerPeriod(uint16 tcr) {
        static const uint64 kDivide[8] = {4, 16, 64, 256, 1024, 1024, 1024, 1024};
        return 4 * kDivide[tcr & 7];
    }
} // namespace

void SH4::SyncTimers() {
    for (int i = 0; i < 3; i++) {
        Timer &t = tmu[i];
        if (!(TSTR & (1 << i))) {
            t.base = cycles;
            continue;
        }
        const uint64 period = TimerPeriod(t.TCR);
        uint64 counts = (cycles - t.base) / period;
        t.base += counts * period;
        if (counts <= t.TCNT) {
            t.TCNT -= static_cast<uint32>(counts);
            continue;
        }
        counts -= static_cast<uint64>(t.TCNT) + 1;
        t.TCR |= 0x0100; // UNF
        const uint64 reload = static_cast<uint64>(t.TCOR) + 1;
        t.TCNT = t.TCOR - static_cast<uint32>(counts % reload);
    }
}

uint64 SH4::NextTimerEvent() const {
    uint64 next = UINT64_MAX;
    for (int i = 0; i < 3; i++) {
        const Timer &t = tmu[i];
        if ((TSTR & (1 << i)) && (t.TCR & 0x0020) && !(t.TCR & 0x0100)) {
            const uint64 at = t.base + (static_cast<uint64>(t.TCNT) + 1) * TimerPeriod(t.TCR);
            next = std::min(next, at);
        }
    }
    return next;
}

// ---------------------------------------------------------------------------------------------------------
// Memory outside main RAM

namespace {
    bool OperandCacheRam(uint32 ccr) {
        return ccr & (1u << 5); // ORA
    }
} // namespace


static uint32 OcIndex(uint32 a, uint32 ccr) {
    const uint32 bit = (ccr & (1u << 7)) ? (a >> 25) & 1 : (a >> 13) & 1; // OIX
    return (a & 0xFFF) | (bit << 12);
}

uint64 SH4::ReadSlow(uint32 a, unsigned size) {
    if (a >= 0xE0000000u) {
        if (a < 0xE4000000u) {
            return sq[(a >> 2) & 15];
        }
        if (a >= 0xFF000000u) {
            return ReadRegister(a, size);
        }
        if ((a >> 25) == (0xF6000000u >> 25)) {
            return TlbRead(a);
        }
        return 0; // (the cache's arrays, the instruction TLB's)
    }
    if ((a & 0xFC000000u) == 0x7C000000u && OperandCacheRam(CCR)) {
        uint64 v = 0;
        std::memcpy(&v, m_ocram.data() + OcIndex(a, CCR), size);
        return v;
    }
    a &= 0x1FFFFFFFu;
    if (a >= 0x1C000000u) {
        return ReadRegister(a | 0xE0000000u, size);
    }
    return bus->Read(a, size);
}

void SH4::WriteSlow(uint32 a, uint64 v, unsigned size) {
    if (a >= 0xE0000000u) {
        if (a < 0xE4000000u) {
            sq[(a >> 2) & 15] = static_cast<uint32>(v);
            return;
        }
        if (a >= 0xFF000000u) {
            WriteRegister(a, v, size);
        } else if ((a >> 25) == (0xF6000000u >> 25)) {
            TlbWrite(a, static_cast<uint32>(v));
        }
        return;
    }
    if ((a & 0xFC000000u) == 0x7C000000u && OperandCacheRam(CCR)) {
        std::memcpy(m_ocram.data() + OcIndex(a, CCR), &v, size);
        return;
    }
    a &= 0x1FFFFFFFu;
    if (a >= 0x1C000000u) {
        WriteRegister(a | 0xE0000000u, v, size);
        return;
    }
    bus->Write(a, v, size);
}

void SH4::ReadMissed(uint32 a) {
    if (boardTime) {
        memory.ReadMiss(cycles, a, CCR & 1);
    }
}

void SH4::WriteMissed(uint32 a) {
    if (boardTime) {
        memory.WriteMiss(cycles, a, CCR & 1);
    }
}

void SH4::CodeMissed(uint32 a) {
    if (boardTime) {
        memory.CodeMiss(cycles, a);
        ++codeNow;
    }
}

// (a longword, two instructions, at a time over the bus)
void SH4::UncachedCode(const BlockTiming &t) {
    if (boardTime) {
        cycles += 16ull * (((t.address + 2 * t.count + 3) >> 2) - (t.address >> 2));
    }
}

// Outside main RAM: the store queues are the CPU's own; its registers are on three clocks; the rest is the board's
void SH4::DeviceTime(uint32 a, unsigned size, bool write) {
    deviceTouches++;
    if (!boardTime || (a >= 0xE0000000u && a < 0xE4000000u) || ((a & 0xFC000000u) == 0x7C000000u && OperandCacheRam(CCR))) {
        return;
    }
    if (a >= 0xE0000000u || (a & 0x1FFFFFFFu) >= 0x1C000000u) {
        const uint32 block = (a >> 16) & 0xFF;
        const bool near = block < 0x80, bus = block < 0xC0; // (the CPU's, the bus's and the DMA's; else the peripherals')
        cycles += write ? (near ? 2 : bus ? 5 : 7) : (near ? 2 : bus ? 7 : 15);
        return;
    }
    if (write) {
        memory.DeviceWrite(cycles, a & 0x1FFFFFFFu, size);
    } else {
        memory.DeviceRead(cycles, a & 0x1FFFFFFFu, size);
    }
}

void SH4::CacheOperation(uint32 a, uint16 op) {
    if (boardTime && IsRam(a)) {
        const unsigned which = (op >> 4) & 15;
        memory.BlockOperation(cycles, a, which == 9 ? MemoryTime::Block::Invalidate : which == 10 ? MemoryTime::Block::Purge : MemoryTime::Block::WriteBack);
    }
}

// The block's time from each way in, less what is counted as its instructions run
void SH4::WorkOutRow(const BlockTiming &t, BlockTiming::Row &row) {
    row.ready = true;
    if (!boardTime || !t.count) {
        return;
    }
    const size_t index = static_cast<size_t>(&row - &t.rows[0][0]);
    const BlockEntry entry = static_cast<BlockEntry>(index / 4);
    const bool pr = index & 1, sz = index & 2;
    // (where it ends: a conditional branch is its last instruction, or the last but one with its slot)
    auto op = [&](uint32 i) { return static_cast<uint16>(t.code[2 * i] | (t.code[2 * i + 1] << 8)); };
    int counted = 0;
    for (uint32 i = 0; i < t.count; i++) {
        counted += s_cycles[op(i)];
    }
    const uint16 last = op(t.count - 1), before = t.count > 1 ? op(t.count - 2) : 0;
    for (int taken = 0; taken < 2; taken++) {
        int count = counted;
        if ((before & 0xFD00) == 0x8D00) {
            count -= taken ? 0 : s_cycles[last]; // (bt/s, bf/s: the slot is the next block's if not taken)
        } else if ((last & 0xFD00) == 0x8900) {
            count += taken;
        }
        const BlockTime time = TimeBlock(t.code, t.count, t.address, entry, taken, sz, pr);
        row.adjust[taken] = static_cast<int16_t>(time.cycles - count);
        row.next[taken] = time.next;
    }
}

// ---------------------------------------------------------------------------------------------------------
// The MMU's table (the UTLB), as the CPU's hardware manual has it: pages of 1 KB, 4 KB, 64 KB and 1 MB

namespace {
    uint32 PageMask(uint32 data) { // (SZ1 and SZ0, bits 7 and 4)
        static constexpr uint32 kMasks[4] = {~0x3FFu, ~0xFFFu, ~0xFFFFu, ~0xFFFFFu};
        return kMasks[((data >> 6) & 2) | ((data >> 4) & 1)];
    }
} // namespace

bool SH4::Translate(uint32 a, uint32 &physical) {
    for (unsigned n = 0; n < 64; n++) {
        const unsigned at = (tlbLast + n) & 63;
        const TlbEntry &e = utlb[at];
        const uint32 mask = PageMask(e.data);
        if (!(e.address & 0x100) || ((e.address ^ a) & mask)) {
            continue;
        }
        // (a page that is not shared is for the process whose number PTEH holds, unless single virtual memory mode is
        // on and the CPU is in privileged mode, as it always is here)
        if (!(e.data & 2) && !(MMUCR & 0x100) && ((e.address ^ PTEH) & 0xFF)) {
            continue;
        }
        physical = (e.data & 0x1FFFFC00u & mask) | (a & ~mask);
        tlbLast = at;
        return true;
    }
    return false;
}

// The table as the CPU writes it: the address array at 0xF6000000, data array 1 at 0xF7000000, the entry in bits 8-13
void SH4::TlbWrite(uint32 a, uint32 v) {
    if (a >= 0xF7000000u) {
        if (a & 0x00800000u) {
            return; // (data array 2: PCMCIA)
        }
        TlbEntry &e = utlb[(a >> 8) & 63];
        e.data = v & 0x1FFFFDFFu;
        e.address = (e.address & ~0x300u) | (v & 0x100) | ((v & 4) << 7); // (V and D are one bit in both arrays)
        return;
    }
    if (a & 0x80) { // (associative: the entry whose page it is)
        for (TlbEntry &e : utlb) {
            if ((e.address & 0x100) && !((e.address ^ v) & PageMask(e.data)) && ((e.data & 2) || !((e.address ^ PTEH) & 0xFF))) {
                e.address = (e.address & ~0x300u) | (v & 0x300);
                e.data = (e.data & ~0x104u) | (v & 0x100) | ((v & 0x200) >> 7);
            }
        }
        return;
    }
    TlbEntry &e = utlb[(a >> 8) & 63];
    e.address = v;
    e.data = (e.data & ~0x104u) | (v & 0x100) | ((v & 0x200) >> 7);
    if ((v & 0x100) && (v & 0xFC000000u) != 0xE0000000u) {
        static int told = 0;
        if (told++ < 8) {
            fprintf(stderr, "sh4: a page at %08X, outside the store queues: not translated\n", v & ~0x3FFu);
        }
    }
}

uint32 SH4::TlbRead(uint32 a) const {
    const TlbEntry &e = utlb[(a >> 8) & 63];
    return a >= 0xF7000000u ? ((a & 0x00800000u) ? 0 : e.data) : e.address;
}

void SH4::TlbLoad() {
    const uint32 entry = ((MMUCR >> 10) & 63) << 8;
    TlbWrite(0xF6000000u | entry, (PTEH & 0xFFFFFCFFu) | (PTEL & 0x100) | ((PTEL & 4) << 7));
    TlbWrite(0xF7000000u | entry, PTEL);
}

void SH4::Prefetch(uint32 a) {
    deviceTouches++;
    if ((a & 0xFC000000u) != 0xE0000000u) {
        if (boardTime && IsRam(a) && a < 0xA0000000u && (CCR & 1)) {
            memory.Prefetch(cycles, a);
        }
        return;
    }
    const unsigned which = (a >> 5) & 1;
    uint32 target = ((QACR[which] & 0x1C) << 24) | (a & 0x03FFFFE0u);
    if (MMUCR & 1) [[unlikely]] {
        // (with the MMU on the queues' addresses are translated, and QACR is not used)
        uint32 physical = 0;
        if (Translate(a, physical)) {
            target = physical & 0x1FFFFFE0u;
        } else {
            static int told = 0;
            if (told++ < 8) {
                fprintf(stderr, "sh4: no page for the store queue at %08X (pc %08X): QACR's area\n", a, PC);
            }
        }
    }
    const uint32 *data = &sq[which * 8];
    if (boardTime) {
        memory.Burst(cycles, target & 0x1FFFFFFFu);
    }
    if (IsRam(target)) {
        ramDirty[(target & (kRamSize - 1)) >> 12] = 1;
        std::memcpy(ram + (target & (kRamSize - 32)), data, 32);
        if (sqWatch) [[unlikely]] {
            sqWatch(sqWatchContext, target & 0x1FFFFFE0u);
        }
        return;
    }
    for (int i = 0; i < 8; i++) {
        bus->Write(target + 4 * i, data[i], 4);
    }
}

// ---------------------------------------------------------------------------------------------------------
// On-chip registers (P4, 0xFF000000 up)

uint64 SH4::ReadRegister(uint32 a, unsigned size) {
    (void)size;
    switch (a) {
    case 0xFF000000: return PTEH;
    case 0xFF000004: return PTEL;
    case 0xFF000008: return TTB;
    case 0xFF00000C: return TEA;
    case 0xFF000010: return MMUCR;
    case 0xFF00001C: return CCR;
    case 0xFF000020: return TRA;
    case 0xFF000024: return EXPEVT;
    case 0xFF000028: return INTEVT;
    case 0xFF000038: return QACR[0];
    case 0xFF00003C: return QACR[1];
    case 0xFF80002C: return PCTRA;
    case 0xFF800028: return RFCR = (RFCR + 1) & 0x3FF; // (refreshes counted: one each time it is read)
    case 0xFF800030: return bus->PortARead(PDTRA);
    case 0xFFA00000: case 0xFFA00010: case 0xFFA00020: case 0xFFA00030: return SAR[(a >> 4) & 3];
    case 0xFFA00004: case 0xFFA00014: case 0xFFA00024: case 0xFFA00034: return DAR[(a >> 4) & 3];
    case 0xFFA00008: case 0xFFA00018: case 0xFFA00028: case 0xFFA00038: return DMATCR[(a >> 4) & 3];
    case 0xFFA0000C: case 0xFFA0001C: case 0xFFA0002C: case 0xFFA0003C: return CHCR[(a >> 4) & 3];
    case 0xFFA00040: return DMAOR;
    case 0xFFD00000: return ICR;
    case 0xFFD00004: return IPRA;
    case 0xFFD00008: return IPRB;
    case 0xFFD0000C: return IPRC;
    case 0xFFD00010: return 0; // (IPRD: not on the SH7091; the BIOS tells main board revisions apart by it)
    case 0xFFD80000: return TOCR;
    case 0xFFD80004: return TSTR;
    case 0xFFD80008: case 0xFFD80014: case 0xFFD80020: return tmu[(a - 0xFFD80008) / 12].TCOR;
    case 0xFFD8000C: case 0xFFD80018: case 0xFFD80024:
        SyncTimers();
        return tmu[(a - 0xFFD8000C) / 12].TCNT;
    case 0xFFD80010: case 0xFFD8001C: case 0xFFD80028:
        SyncTimers();
        return tmu[(a - 0xFFD80010) / 12].TCR;
    case 0xFF000030: return 0x040205C1; // PVR: the processor version (SH7091)
    // The real-time clock: R64CNT counts at 128 Hz (the CPU's time); the rest read as written
    case 0xFFC80000: return static_cast<uint8_t>((cycles * 128 / 200000000) & 0x7F);
    // SCFSR2: the serial port's transmitter is always empty; RDF and DR while a device on it has bytes for the game
    case 0xFFE80010: return 0x0060 | (serial && serial->Available() ? 0x0003 : 0);
    case 0xFFE80014: return serial ? serial->Read() : 0; // SCFRDR2
    case 0xFFE8001C: return serial ? std::min(serial->Available(), 16u) : 0; // SCFDR2 (the bytes received)
    default: break;
    }
    if (getenv("NAOMICOMP_TRACE_ONCHIP")) {
        fprintf(stderr, "sh4: on-chip read %08X (pc %08X)\n", a, PC);
    }
    return misc[(a ^ (a >> 16)) & 63];
}

void SH4::WriteRegister(uint32 a, uint64 value64, unsigned size) {
    (void)size;
    const uint32 v = static_cast<uint32>(value64);
    switch (a) {
    case 0xFF000000: PTEH = v; return;
    case 0xFF000004: PTEL = v; return;
    case 0xFF000008: TTB = v; return;
    case 0xFF00000C: TEA = v; return;
    case 0xFF000010:
        MMUCR = v & ~4u; // (TI, invalidate everything, reads 0)
        if (v & 4) {
            for (TlbEntry &e : utlb) {
                e.address &= ~0x100u;
                e.data &= ~0x100u;
            }
        }
        return;
    case 0xFF00001C:
        CCR = v & ~0x808u; // (the two invalidate bits read 0)
        ++codeNow;
        if (v & 0x008) {
            memory.InvalidateOperand();
        }
        if (v & 0x800) {
            memory.InvalidateCode();
        }
        return;
    case 0xFF000020: TRA = v; return;
    case 0xFF000024: EXPEVT = v; return;
    case 0xFF000028: INTEVT = v; return;
    case 0xFF000038: QACR[0] = v; return;
    case 0xFF00003C: QACR[1] = v; return;
    case 0xFF80002C: PCTRA = v; return;
    case 0xFF800028: RFCR = v & 0x3FF; return;
    case 0xFF800030:
        PDTRA = v;
        bus->PortAWrite(v);
        return;
    case 0xFFA00000: case 0xFFA00010: case 0xFFA00020: case 0xFFA00030: SAR[(a >> 4) & 3] = v; return;
    case 0xFFA00004: case 0xFFA00014: case 0xFFA00024: case 0xFFA00034: DAR[(a >> 4) & 3] = v; return;
    case 0xFFA00008: case 0xFFA00018: case 0xFFA00028: case 0xFFA00038: DMATCR[(a >> 4) & 3] = v & 0x00FFFFFF; return;
    case 0xFFA0000C: case 0xFFA0001C: case 0xFFA0002C: case 0xFFA0003C: CHCR[(a >> 4) & 3] = v; return;
    case 0xFFA00040: DMAOR = v; return;
    case 0xFFD00000: ICR = static_cast<uint16>(v); RecalcInterrupts(); return;
    case 0xFFD00004: IPRA = static_cast<uint16>(v); RecalcInterrupts(); return;
    case 0xFFD00008: IPRB = static_cast<uint16>(v); RecalcInterrupts(); return;
    case 0xFFD0000C: IPRC = static_cast<uint16>(v); RecalcInterrupts(); return;
    case 0xFFD00010: return;
    case 0xFFD80000: TOCR = static_cast<uint8>(v); return;
    case 0xFFD80004:
        SyncTimers();
        TSTR = static_cast<uint8>(v);
        for (auto &t : tmu) {
            t.base = cycles;
        }
        return;
    case 0xFFD80008: case 0xFFD80014: case 0xFFD80020: tmu[(a - 0xFFD80008) / 12].TCOR = v; return;
    case 0xFFD8000C: case 0xFFD80018: case 0xFFD80024:
        SyncTimers();
        tmu[(a - 0xFFD8000C) / 12].TCNT = v;
        return;
    case 0xFFD80010: case 0xFFD8001C: case 0xFFD80028: {
        SyncTimers();
        Timer &t = tmu[(a - 0xFFD80010) / 12];
        // (UNF is cleared by writing 0 to it, and cannot be set by a write)
        t.TCR = static_cast<uint16>((v & 0x02FF & ~0x0100u) | (t.TCR & v & 0x0100));
        RecalcInterrupts();
        return;
    }
    case 0xFFE8000C: // SCFTDR2: the serial port, which games print debugging text to (or a device is on)
        if (serial) {
            serial->Write(static_cast<uint8_t>(v));
            return;
        }
        if (getenv("NAOMICOMP_SERIAL")) {
            fputc(static_cast<int>(v & 0xFF), stderr);
        }
        return;
    default: break;
    }
    misc[(a ^ (a >> 16)) & 63] = v;
}

} // namespace naomicomp

namespace naomicomp {

void SH4::Serialize(Archive &ar) {
    ar.Mark(0x53483420);
    ar.Pod(R);
    ar.Pod(bank);
    ar.Pod(PC);
    ar.Pod(PR);
    ar.Pod(GBR);
    ar.Pod(VBR);
    ar.Pod(SSR);
    ar.Pod(SPC);
    ar.Pod(SGR);
    ar.Pod(DBR);
    ar.Pod(MACH);
    ar.Pod(MACL);
    ar.Pod(sr);
    ar.Pod(T);
    uint32 fpscr = FPSCR;
    ar.Pod(fpscr);
    FPSCR = fpscr;
    ar.Pod(FPUL);
    ar.Pod(fr);
    ar.Pod(xf);
    ar.Pod(sq);
    ar.Pod(cycles);
    ar.Pod(memory);
    MemoryTime::changes++;
    MemoryTime::codeChanges++; // (the caches as a state has them: not as they were)
    ++codeNow;
    ar.Pod(blockEntry);
    ar.Pod(sleeping);
    ar.Pod(irlCode);
    ar.Pod(irlLevel);
    ar.Pod(ICR);
    ar.Pod(IPRA);
    ar.Pod(IPRB);
    ar.Pod(IPRC);
    ar.Pod(IPRD);
    ar.Pod(INTEVT);
    ar.Pod(EXPEVT);
    ar.Pod(TRA);
    ar.Pod(tmu);
    ar.Pod(TOCR);
    ar.Pod(TSTR);
    ar.Pod(QACR);
    ar.Pod(RFCR);
    ar.Pod(CCR);
    ar.Pod(MMUCR);
    if (MMUCR & 1) {
        ar.Pod(utlb);
    }
    ar.Pod(PTEH);
    ar.Pod(PTEL);
    ar.Pod(TTB);
    ar.Pod(TEA);
    ar.Pod(PCTRA);
    ar.Pod(PDTRA);
    ar.Pod(misc);
    ar.Pod(m_ocram);
    ar.Pod(SAR);
    ar.Pod(DAR);
    ar.Pod(DMATCR);
    ar.Pod(CHCR);
    ar.Pod(DMAOR);
    if (!ar.Saving()) {
        // (every page of translated code is compared again; the interrupt state is worked out again)
        for (uint32 &e : pageEpoch) {
            e++;
        }
        RecalcInterrupts();
    }
}

} // namespace naomicomp

namespace naomicomp {

void SH4::Describe(FILE *out) const {
    for (int i = 0; i < 16; i++) {
        fprintf(out, "sh4.R%d %08X\n", i, R[i]);
    }
    for (int i = 0; i < 8; i++) {
        fprintf(out, "sh4.bank%d %08X\n", i, bank[i]);
    }
    fprintf(out, "sh4.PC %08X\nsh4.PR %08X\nsh4.GBR %08X\nsh4.VBR %08X\nsh4.SSR %08X\nsh4.SPC %08X\nsh4.SGR %08X\nsh4.DBR %08X\n",
            PC, PR, GBR, VBR, SSR, SPC, SGR, DBR);
    fprintf(out, "sh4.MACH %08X\nsh4.MACL %08X\nsh4.SR %08X\nsh4.FPSCR %08X\nsh4.FPUL %08X\n", MACH, MACL, GetSR(), FPSCR, FPUL);
    for (int i = 0; i < 16; i++) {
        fprintf(out, "sh4.FR%d %08X\nsh4.XF%d %08X\n", i, fr[i], i, xf[i]);
    }
    fprintf(out, "sh4.ICR %04X\nsh4.IPRA %04X\nsh4.IPRB %04X\nsh4.IPRC %04X\nsh4.INTEVT %08X\nsh4.EXPEVT %08X\n", ICR, IPRA, IPRB, IPRC, INTEVT, EXPEVT);
    for (int i = 0; i < 3; i++) {
        fprintf(out, "sh4.TMU%d.TCOR %08X\nsh4.TMU%d.TCR %04X\n", i, tmu[i].TCOR, i, tmu[i].TCR);
    }
    fprintf(out, "sh4.TOCR %02X\nsh4.TSTR %02X\nsh4.QACR0 %08X\nsh4.QACR1 %08X\nsh4.RFCR-set %d\nsh4.CCR %08X\nsh4.MMUCR %08X\n", TOCR, TSTR,
            QACR[0], QACR[1], RFCR != 0, CCR, MMUCR);
    fprintf(out, "sh4.PTEH %08X\nsh4.PTEL %08X\nsh4.TTB %08X\nsh4.PCTRA %08X\nsh4.PDTRA %08X\n", PTEH, PTEL, TTB, PCTRA, PDTRA);
    for (int i = 0; i < 64; i++) {
        if (misc[i]) {
            fprintf(out, "sh4.misc%d %08X\n", i, misc[i]);
        }
    }
    for (int i = 0; i < 4; i++) {
        fprintf(out, "sh4.DMA%d %08X %08X %08X %08X\n", i, SAR[i], DAR[i], DMATCR[i], CHCR[i]);
    }
    fprintf(out, "sh4.DMAOR %08X\n", DMAOR);
}

} // namespace naomicomp
