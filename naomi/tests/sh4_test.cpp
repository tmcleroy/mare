// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Small programs run on the SH-4 interpreter, checked against results worked out by hand from the manual.
#include "sh4.h"

#include <cstdio>
#include <vector>

using namespace naomicomp;

namespace {
struct NullBus : Bus {
    uint64 Read(uint32, unsigned) override { return 0; }
    void Write(uint32, uint64, unsigned) override {}
    uint16 Fetch(uint32) override { return 0x0009; }
};

int g_failures = 0;
void Expect(const char *what, uint64 got, uint64 want) {
    if (got != want) {
        printf("FAIL %s: got %llX, want %llX\n", what, static_cast<unsigned long long>(got), static_cast<unsigned long long>(want));
        g_failures++;
    }
}

struct Machine {
    std::vector<uint8> ram = std::vector<uint8>(SH4::kRamSize);
    NullBus bus;
    SH4 cpu;
    Machine() {
        cpu.ram = ram.data();
        cpu.bus = &bus;
        cpu.SetSR(0x700000F0);
    }
    // Places the program at 0x8C010000 and runs until it reaches its end (a branch to itself)
    void Run(std::initializer_list<uint16> code) {
        uint32 a = 0x00010000;
        for (uint16 op : code) {
            ram[a] = op & 0xFF;
            ram[a + 1] = op >> 8;
            a += 2;
        }
        ram[a] = 0xFE; // bra .
        ram[a + 1] = 0xAF;
        ram[a + 2] = 0x09;
        ram[a + 3] = 0x00;
        const uint32 end = 0x8C000000 + a;
        cpu.PC = 0x8C010000;
        for (int i = 0; i < 100000 && cpu.PC != end; i++) {
            cpu.Step();
        }
    }
};
} // namespace

int main() {
    {
        // Unsigned 32 / 16 division by the manual's div1 sequence: 1000 / 7
        Machine m;
        m.cpu.R[1] = 7 << 16; // divisor in the top half
        m.cpu.R[0] = 1000;
        m.Run({0x0019, // div0u
               // 16 x div1 r1,r0
               0x3014, 0x3014, 0x3014, 0x3014, 0x3014, 0x3014, 0x3014, 0x3014, 0x3014, 0x3014, 0x3014, 0x3014, 0x3014,
               0x3014, 0x3014, 0x3014,
               0x4024, // rotcl r0
               0x600D}); // extu.w r0,r0
        Expect("div1 quotient", m.cpu.R[0], 142);
    }
    {
        Machine m;
        m.cpu.R[0] = 0x80000010;
        m.cpu.R[1] = static_cast<uint32>(-4);
        m.Run({0x401C}); // shad r1,r0
        Expect("shad right", m.cpu.R[0], 0xF8000001);
        m.cpu.R[2] = 0x80000010;
        m.cpu.R[1] = static_cast<uint32>(-4);
        m.Run({0x421D}); // shld r1,r2
        Expect("shld right", m.cpu.R[2], 0x08000001);
    }
    {
        // A loop with a delayed branch: r0 = 5 + 4 + 3 + 2 + 1
        Machine m;
        m.Run({0xE105,          // mov #5,r1
               0xE000,          // mov #0,r0
               0x301C,          // loop: add r1,r0
               0x4110,          // dt r1
               0x8FFC,          // bf/s loop
               0x0009});        // nop
        Expect("loop sum", m.cpu.R[0], 15);
    }
    {
        // The word 0x0000 after a delayed branch goes by as a nop does
        Machine m;
        m.Run({0xE105,   // mov #5,r1
               0xA001,   // bra over the next
               0x0000,
               0xE107,   // (jumped over) mov #7,r1
               0x7101}); // add #1,r1
        Expect("0x0000 in a delay slot", m.cpu.R[1], 6);
    }
    {
        // Floating point: 3 * 4 + 0.5 in single precision; then the pair move with SZ
        Machine m;
        m.cpu.SetFPSCR(0);
        m.cpu.fr[0] = 0x40400000; // 3
        m.cpu.fr[1] = 0x40800000; // 4
        m.cpu.fr[2] = 0x3F000000; // 0.5
        m.Run({0xF012,  // fmul fr1,fr0 -> fr0 = 12
               0xF02E}); // fmac fr0,fr2,fr0 ... fr0 = fr0*fr2 + fr0 = 12*0.5+12
        Expect("fmac", m.cpu.fr[0], 0x41900000); // 18
        m.cpu.SetFPSCR(kFpscrSZ);
        m.cpu.fr[4] = 0x11111111;
        m.cpu.fr[5] = 0x22222222;
        m.Run({0xF14C}); // fmov dr4,xd0 (n=1: XD0)
        Expect("fmov xd low", m.cpu.xf[0], 0x11111111);
        Expect("fmov xd high", m.cpu.xf[1], 0x22222222);
        m.Run({0xFBFD}); // frchg: banks swap
        Expect("frchg", m.cpu.fr[0], 0x11111111);
    }
    {
        // Double precision: 1.0 / 3.0 with PR
        Machine m;
        m.cpu.SetFPSCR(kFpscrPR);
        m.cpu.FPUL = 1;
        m.Run({0xF02D, // float fpul,dr0
               0xE203, // mov #3,r2
               0x422A, // lds r2,... (lds r2,pr: just a filler)
               0x425A, // lds r2,fpul
               0xF22D, // float fpul,dr2
               0xF023}); // fdiv dr2,dr0
        const double third = 1.0 / 3.0;
        uint64 bits;
        std::memcpy(&bits, &third, 8);
        Expect("fdiv double", (static_cast<uint64>(m.cpu.fr[0]) << 32) | m.cpu.fr[1], bits);
    }
    {
        // The register bank: R0 seen in the other bank after ldc to Rn_BANK, and swapped by SR.RB
        Machine m;
        m.cpu.SetSR(0x700000F0); // MD, RB, BL
        m.cpu.R[0] = 0x1234;
        m.cpu.SetSR(0x500000F0); // RB clear: bank 0 now in R0-R7
        Expect("bank swap", m.cpu.bank[0], 0x1234);
    }
    {
        // Timer 0 runs down and its interrupt is taken at VBR + 0x600
        Machine m;
        m.cpu.SetSR(0x40000000); // MD, mask 0
        m.cpu.VBR = 0x8C000000;
        m.cpu.Write16(0xFFD00004, 0x1000);    // IPRA: timer 0 at level 1
        m.cpu.Write32(0xFFD80008, 9);         // TCOR0
        m.cpu.Write32(0xFFD8000C, 9);         // TCNT0
        m.cpu.Write16(0xFFD80010, 0x0020);    // TCR0: UNIE, divide by 4
        m.cpu.Write8(0xFFD80004, 1);          // start
        m.cpu.Write16(0x8C010000, 0xAFFE); // bra .
        m.cpu.Write16(0x8C010002, 0x0009); // nop
        m.cpu.PC = 0x8C010000;
        for (int i = 0; i < 0x200 && m.cpu.PC != 0x8C000600; i++) {
            m.cpu.Run(m.cpu.cycles + 1);
        }
        Expect("timer interrupt", m.cpu.PC, 0x8C000600);
        Expect("intevt", m.cpu.Read32(0xFF000028), 0x400);
    }
    printf(g_failures ? "sh4_test: %d failures\n" : "sh4_test: all passed\n", g_failures);
    return g_failures != 0;
}
