// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
#include "sh4_memory.h"

#include <cstring>

namespace naomicomp {

namespace {
    // CPU cycles (200 MHz)
    constexpr uint32_t kLine = 15;       // a line's first words, its row open
    constexpr uint32_t kRow = 12;        // another row to open first (a console's 10, and a bus cycle: the board's BIOS sets one more to close a row)
    constexpr uint32_t kWriteLine = 8;   // a line written back
    constexpr uint32_t kStoreFill = 22;  // a line fetched for a store (the CPU goes on)
    constexpr uint32_t kUncachedWrite = 10;
    constexpr uint32_t kPrefetchFill = 14;
    constexpr uint32_t kCopyBack = 12;   // a line written back by ocbp or ocbwb
    constexpr uint32_t kBurst = 12;      // 32 bytes from a store queue

    struct Cost {
        uint32_t read[3]; // (a byte, a word, a longword)
        uint32_t write;
    };
    // By what answers (physical addresses). The G1 bus's registers and the sound board's writes are guesses
    Cost Device(uint32_t a) {
        if (a >= 0x04000000u && a < 0x08000000u) {
            return {{94, 94, 94}, 24}; // texture memory
        }
        if (a >= 0x10000000u) {
            return {{94, 94, 94}, 12}; // the tile accelerator's FIFO (written)
        }
        if (a < 0x00200000u) {
            return {{96, 131, 205}, 96}; // the BIOS ROM
        }
        if (a < 0x005F0000u) {
            return {{87, 115, 172}, 87}; // the board's battery RAM (the console's flash)
        }
        if (a >= 0x005F7000u && a < 0x005F7100u) {
            return {{87, 115, 115}, 26}; // the cart (G1)
        }
        if (a < 0x005F8000u) {
            return {{17, 17, 17}, 12}; // the system bus's registers
        }
        if (a < 0x00600000u) {
            return {{75, 75, 75}, 26}; // the PowerVR2's
        }
        return {{251, 251, 251}, 24}; // the sound board and what else is on G2
    }
} // namespace

// The SDRAM as the board's BIOS sets it up (MCR C0121214): four 64 Mbit chips of 4 banks, rows of 2 KB, the banks 8 MB each
uint32_t MemoryTime::Row(uint32_t a) {
    changes++;
    const uint32_t bank = (a >> 23) & 3, open = ((a & 0x007FFFFFu) >> 11) + 1;
    if (row[bank] == open) {
        return 0;
    }
    row[bank] = open;
    return kRow;
}

// A line written to goes back to memory when another takes its place, after the new one's first words
void MemoryTime::Victim(uint32_t tag) {
    changes++;
    if ((tag & (kValid | kDirty)) == (kValid | kDirty)) {
        busFree += kWriteLine + Row(tag);
    }
}

void MemoryTime::ReadMiss(uint64_t &now, uint32_t a, bool cached) {
    changes++;
    uint32_t &tag = operand[(a >> 5) & (kOperandLines - 1)];
    if ((tag & kComing) && (tag & ~(kDirty | kComing)) == Key(a)) {
        // (a line PREF asked for: there, or waited for)
        tag &= ~kComing;
        for (const auto &c : coming) {
            if (c.line == Key(a) && c.at > now) {
                now = c.at;
            }
        }
        return;
    }
    const uint64_t start = Start(now);
    now = busFree = start + kLine + Row(a);
    if (cached && !(a & 0x20000000u)) {
        Victim(tag);
        tag = Key(a);
    }
}

void MemoryTime::WriteMiss(uint64_t &now, uint32_t a, bool cached) {
    changes++;
    uint32_t &tag = operand[(a >> 5) & (kOperandLines - 1)];
    if ((tag & ~(kDirty | kComing)) == Key(a)) {
        if (tag & kComing) {
            ReadMiss(now, a, cached);
        }
        tag |= kDirty;
        return;
    }
    const uint64_t start = Start(now);
    now = start;
    if (!cached || (a & 0x20000000u)) {
        busFree = start + kUncachedWrite + Row(a);
        return;
    }
    now += 2;
    const uint32_t opened = Row(a);
    busFree = start + kLine + opened;
    Victim(tag);
    if (busFree < start + kStoreFill + opened) {
        busFree = start + kStoreFill + opened;
    }
    tag = Key(a) | kDirty;
}

void MemoryTime::CodeMiss(uint64_t &now, uint32_t a) {
    changes++;
    codeChanges++;
    const uint64_t start = Start(now);
    now = busFree = start + kLine - 1 + Row(a);
    code[(a >> 5) & (kCodeLines - 1)] = Key(a);
}

void MemoryTime::Prefetch(uint64_t &now, uint32_t a) {
    changes++;
    uint32_t &tag = operand[(a >> 5) & (kOperandLines - 1)];
    if ((tag & ~(kDirty | kComing)) == Key(a)) {
        return;
    }
    const uint64_t start = Start(now);
    now = start + 2;
    busFree = start + kPrefetchFill + Row(a);
    coming[nextComing].line = Key(a);
    coming[nextComing].at = busFree;
    nextComing = (nextComing + 1) & 3;
    Victim(tag);
    tag = Key(a) | kComing;
}

void MemoryTime::BlockOperation(uint64_t &now, uint32_t a, Block what) {
    changes++;
    uint32_t &tag = operand[(a >> 5) & (kOperandLines - 1)];
    if ((tag & ~(kDirty | kComing)) != Key(a)) {
        return;
    }
    if ((tag & kDirty) && what != Block::Invalidate) {
        now = Start(now);
        busFree = now + kCopyBack + Row(a);
    }
    tag = what == Block::WriteBack ? Key(a) : 0;
}

void MemoryTime::Burst(uint64_t &now, uint32_t target) {
    changes++;
    const uint64_t start = Start(now);
    now = start + 2;
    if ((target & 0x1C000000u) == 0x0C000000u) {
        busFree = start + kBurst + Row(target);
    } else if (target >= 0x10000000u) {
        busFree = start + kBurst; // (the tile accelerator, texture memory through it)
    } else {
        busFree = start + (target >= 0x04000000u ? 76 : 4 * Device(target).write);
    }
}

void MemoryTime::DeviceRead(uint64_t &now, uint32_t a, unsigned size) {
    now = busFree = Start(now) + Device(a).read[size >= 4 ? 2 : size - 1];
}

void MemoryTime::DeviceWrite(uint64_t &now, uint32_t a, unsigned size) {
    (void)size;
    now = Start(now);
    busFree = now + Device(a).write;
}

void MemoryTime::InvalidateOperand() {
    changes++;
    std::memset(operand, 0, sizeof(operand));
}

void MemoryTime::InvalidateCode() {
    changes++;
    codeChanges++;
    std::memset(code, 0, sizeof(code));
}

} // namespace naomicomp
