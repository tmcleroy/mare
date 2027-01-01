// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Readable rewrites of the game's routines (docs/READABLE.md): a routine written again as C++ with names, run in the
// game's code's place at the routine's address (SH4::SetNativeCall).
//
// A rewrite leaves exactly what the game's code would: the same bytes in RAM (the stack's included, below the stack
// pointer too), the same registers (except those it names free), the same cycle count, and it hands back where the
// game's code would (to PR, or on to a routine the game's code goes to with a jump). The cycles matter here: the SH-4's
// count drives the board's events (the frame, the timers, the DMAs), so a rewrite says which of the game's blocks it
// passes through (Guest::Block, the costs read from the code), and where the game's code would have stopped at a block
// to let the board catch up, the rewrite steps aside: what it did is undone and the game's code runs that call.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace naomicomp {

class SH4;

namespace rewrite {

// Registers a rewrite may leave other than the game's code does (no caller reads them): bit n for Rn, and
enum : uint32_t {
    kFreeT = 1u << 16,
    kFreeMac = 1u << 17, // MACH and MACL
    kFreePr = 1u << 18,
};
inline constexpr uint32_t FreeR(int n) {
    return 1u << n;
}

// The SH-4's sign extensions (mov.b and mov.w loads, exts.b, exts.w)
inline constexpr uint32_t Sext8(uint32_t v) {
    return static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(v)));
}
inline constexpr uint32_t Sext16(uint32_t v) {
    return static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(v)));
}

// What a rewrite works with: the CPU (its registers and memory, c.R[n], c.Read32 ...), and the steps that keep it in
// step with the game's code
class Guest {
public:
    explicit Guest(SH4 &cpu) : c(cpu) {}
    SH4 &c;

    // The game's code would start the block at `address` here: the cycles it takes are counted (from the code's bytes,
    // as the translator and the interpreter count them); before that, if the CPU would stop there for the board, the
    // rewrite steps aside (Block does not return: the call is undone and the game's code runs)
    void Block(uint32_t address);
    // Calls the game's routine at `address` as the game's code does (jsr / bsr): PR set to `returnTo` (the address after
    // the call's delay slot, where the game's code goes on), run to its return there with the stack as it was.
    // `Block(returnTo)` is counted here as it would be when the game's code reaches it
    void Call(uint32_t address, uint32_t returnTo);
    // The stack: the game's pushes and pops (mov.l rN,@-r15; mov.l @r15+,rN)
    void Push(uint32_t value);
    uint32_t Pop();
    // Hands back: to PR (rts), or on to `address` (a jump or bra to another routine, which runs as the game's code)
    void Return();
    void GoTo(uint32_t address);
    // (the stepping aside)
    struct StepAside {};
    // Block starts passed where the CPU would have stopped, after a write outside RAM (which cannot be undone, so the
    // rewrite could not step aside): not as the game's code would run
    unsigned late = 0;
    // Checking (NAOMICOMP_REWRITE_CHECK): the rewrite runs through the block starts where the CPU would stop, as the
    // game's code is then run to compare (both late for the board); `crossed` counts them
    bool through = false;
    unsigned crossed = 0;

private:
    size_t m_scanned = 0;
    bool m_committed = false;
    void AtBlock();
    // A conditional branch ending the last block (its address): what it adds when taken is counted once the next
    // block is known (taken unless the next is the one after it; for bt/s and bf/s, after it is the delay slot)
    uint32_t m_conditional = 0;
    void Settle(uint32_t next);
};

using Fn = void (*)(Guest &g);

struct Rewrite {
    uint32_t address = 0; // where the routine starts (a block's start, reached only by calls or jumps)
    const char *name = "";
    Fn fn = nullptr;
    uint32_t free = 0; // the registers it may leave otherwise (kFree..., FreeR)
    // The routine's code: its length in bytes and their CRC-32 (zlib's), checked before each call (the game loads code
    // over code: where the bytes differ the game's code runs)
    uint32_t length = 0, crc = 0;
    // When the rewrite stands in (none: always). Asked before each call; when it says no, the game's code runs that
    // call (a routine whose other paths write outside RAM, or wait, or are not written yet)
    bool (*when)(SH4 &cpu) = nullptr;
};

// The rewrites in the game's code's place (on the CPU's native calls), unless NAOMICOMP_REWRITES=0;
// NAOMICOMP_SKIP_REWRITES=Name,Name leaves some out; NAOMICOMP_REWRITE_CHECK=1 checks each against the game's code at
// every call (docs/READABLE.md); the counts are printed at the end with the check or NAOMICOMP_REWRITE_STATS=1
void Install(SH4 &cpu, const std::vector<Rewrite> &rewrites);

// The calls of each rewrite: run, stepped aside, checked and differing (a check's report)
struct Counts {
    std::string name;
    uint64_t calls = 0, aside = 0, checked = 0, through = 0, differed = 0, otherCode = 0, notNow = 0, late = 0;
};
std::vector<Counts> Totals();
void PrintTotals();

} // namespace rewrite
} // namespace naomicomp
