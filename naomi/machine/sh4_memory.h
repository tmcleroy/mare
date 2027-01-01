// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// What the SH-4's memory accesses cost: which lines its two caches hold (only which: what is in memory is always up to
// date here), and the one bus everything they miss goes over. The costs are a console's, measured (docs/TIMING.md).
// Only the game's own loads and stores go through this (SH4::Load32 and so on); C++ that looks at memory does not.
#pragma once

#include <cstdint>

namespace naomicomp {

struct MemoryTime {
    static constexpr uint32_t kOperandLines = 512, kCodeLines = 256; // 16 KB and 8 KB, 32-byte lines, one way
    // A line's tag: its physical address, with these below. An address in P2 (uncached) has bit 29 set and never matches
    static constexpr uint32_t kValid = 1, kDirty = 2, kComing = 4;
    static constexpr uint32_t kAddress = 0x3FFFFFE0u;
    uint32_t operand[kOperandLines] = {};
    uint32_t code[kCodeLines] = {};
    uint32_t row[4] = {};   // the row open in each of the SDRAM's banks, plus one
    uint64_t busFree = 0;   // when the bus is done with what it was last given
    struct {
        uint32_t line = 0;
        uint32_t pad = 0;
        uint64_t at = 0;
    } coming[4];            // lines being fetched by PREF, and when they are there
    uint32_t nextComing = 0;
    uint32_t pad = 0;
    // (every call below that can change a tag or an open row counts here, outside what a state keeps: the wait-loop
    // skip's look at whether the caches are as they were, SH4::IdleVisit)
    static inline thread_local uint64_t changes = 0;
    // (as changes, the code tags only: what a block's look at them last found holds until this moves)
    static inline thread_local uint64_t codeChanges = 0;

    static uint32_t Key(uint32_t a) {
        return (a & kAddress) | kValid;
    }
    bool ReadHit(uint32_t a) const {
        return (operand[(a >> 5) & (kOperandLines - 1)] & ~kDirty) == Key(a);
    }
    bool WriteHit(uint32_t a) const {
        return operand[(a >> 5) & (kOperandLines - 1)] == (Key(a) | kDirty);
    }
    bool CodeHit(uint32_t a) const {
        return code[(a >> 5) & (kCodeLines - 1)] == Key(a);
    }

    // Each moves `now` (the CPU's cycle count) on by what the CPU waits. `cached`: CCR.OCE
    void ReadMiss(uint64_t &now, uint32_t a, bool cached);
    void WriteMiss(uint64_t &now, uint32_t a, bool cached);
    void CodeMiss(uint64_t &now, uint32_t a);
    void Prefetch(uint64_t &now, uint32_t a);
    // ocbi, ocbp, ocbwb
    enum class Block { Invalidate, Purge, WriteBack };
    void BlockOperation(uint64_t &now, uint32_t a, Block what);
    // A store queue sent to `target` (physical)
    void Burst(uint64_t &now, uint32_t target);
    // Outside main RAM: the board and the CPU's own registers (a read waits; a write is left to the bus)
    void DeviceRead(uint64_t &now, uint32_t a, unsigned size);
    void DeviceWrite(uint64_t &now, uint32_t a, unsigned size);
    void InvalidateOperand();
    void InvalidateCode();

private:
    // When an access to RAM handed to the bus at `now` starts, and what opening its row adds
    uint64_t Start(uint64_t now) const {
        return now > busFree ? now : busFree;
    }
    uint32_t Row(uint32_t a);
    void Victim(uint32_t tag);
};

} // namespace naomicomp
