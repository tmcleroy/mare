// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The model of the SH-4's caches and bus (machine/sh4_memory.h) over the loops skmp's console tests timed
// (shrike4-rtl, rtl/v1/spec: caches-sq.md 6.1 and bsc-memmap.md 6.4): CPU cycles for each time round, the console's and
// the model's. The console closes an SDRAM row a bus cycle sooner than the board (2 CPU cycles a row).
#include "../machine/sh4_memory.h"

#include <cmath>
#include <cstdio>
#include <functional>

using naomicomp::MemoryTime;

int main() {
    struct Loop {
        const char *name;
        double console;
        double body;   // the loop's own cycles, everything a hit
        unsigned rows; // (rows opened each time round: the board's 2 cycles taken off)
        std::function<void(MemoryTime &, uint64_t &, uint32_t)> once;
        std::function<void(MemoryTime &)> before;
    };
    constexpr uint32_t kRam = 0x0C100000u, kUncached = 0xAC100000u;
    auto clean = [](MemoryTime &) {};
    auto dirty = [](MemoryTime &m) {
        for (uint32_t i = 0; i < MemoryTime::kOperandLines; i++) {
            m.operand[i] = MemoryTime::Key(0x0C200000u + i * 32) | MemoryTime::kDirty;
        }
    };
    const Loop loops[] = {
        {"load, a new line each time", 18.42, 3.17, 0, [](MemoryTime &m, uint64_t &t, uint32_t i) { m.ReadMiss(t, kRam + i * 32, true); }, clean},
        {"... a line written to in its place", 41.89, 3.17, 2, [](MemoryTime &m, uint64_t &t, uint32_t i) { m.ReadMiss(t, kRam + i * 32, true); }, dirty},
        {"... a new row each time", 28.10, 3.17, 1, [](MemoryTime &m, uint64_t &t, uint32_t i) { m.ReadMiss(t, kRam + i * 4128, true); }, clean},
        {"... uncached", 18.40, 3.17, 0, [](MemoryTime &m, uint64_t &t, uint32_t i) { m.ReadMiss(t, kUncached + i * 32, true); }, clean},
        {"store, a new line each time", 22.15, 3.17, 0, [](MemoryTime &m, uint64_t &t, uint32_t i) { m.WriteMiss(t, kRam + i * 32, true); }, clean},
        {"... a line written to in its place", 41.60, 3.17, 2, [](MemoryTime &m, uint64_t &t, uint32_t i) { m.WriteMiss(t, kRam + i * 32, true); }, dirty},
        {"... 8 turns of delay after it", 28.23, 26.17, 0, [](MemoryTime &m, uint64_t &t, uint32_t i) { m.WriteMiss(t, kRam + i * 32, true); }, clean},
        {"... uncached", 10.12, 3.17, 0, [](MemoryTime &m, uint64_t &t, uint32_t i) { m.WriteMiss(t, kUncached + i * 4, true); }, clean},
        {"pref, a new line each time", 14.35, 3.17, 0, [](MemoryTime &m, uint64_t &t, uint32_t i) { m.Prefetch(t, kRam + i * 32); }, clean},
        {"pref of a store queue to RAM", 12.07, 1, 0, [](MemoryTime &m, uint64_t &t, uint32_t i) { m.Burst(t, kRam + i * 32); }, clean},
        {"ocbwb of a line written to", 12.21, 3.17, 0, [](MemoryTime &m, uint64_t &t, uint32_t i) {
             m.operand[i & 511] = MemoryTime::Key(kRam + i * 32) | MemoryTime::kDirty;
             m.BlockOperation(t, kRam + i * 32, MemoryTime::Block::WriteBack);
         }, clean},
        {"code, a new line each time", 22.46, 8.34, 0, [](MemoryTime &m, uint64_t &t, uint32_t i) { m.CodeMiss(t, kRam + i * 32); }, clean},
        {"a system bus register read", 18.00, 1, 0, [](MemoryTime &m, uint64_t &t, uint32_t) { m.DeviceRead(t, 0x005F689Cu, 4); }, clean},
        {"a PowerVR2 register read", 76.00, 1, 0, [](MemoryTime &m, uint64_t &t, uint32_t) { m.DeviceRead(t, 0x005F8000u, 4); }, clean},
        {"texture memory read", 97.75, 1, 0, [](MemoryTime &m, uint64_t &t, uint32_t i) { m.DeviceRead(t, 0x04000000u + i * 4, 4); }, clean},
        {"texture memory written", 23.75, 1, 0, [](MemoryTime &m, uint64_t &t, uint32_t i) { m.DeviceWrite(t, 0x04000000u + i * 4, 4); }, clean},
    };
    double sum = 0;
    int n = 0;
    printf("%-38s %9s %9s\n", "", "console", "here");
    for (const Loop &l : loops) {
        MemoryTime m;
        l.before(m);
        uint64_t now = 0, from = 0;
        double left = 0;
        constexpr uint32_t kWarm = 16, kTimes = 256;
        for (uint32_t i = 0; i < kWarm + kTimes; i++) {
            if (i == kWarm) {
                from = now;
            }
            left += l.body;
            const uint64_t whole = static_cast<uint64_t>(left);
            now += whole;
            left -= static_cast<double>(whole);
            l.once(m, now, i);
        }
        const double here = static_cast<double>(now - from) / kTimes - 2.0 * l.rows;
        printf("%-38s %9.2f %9.2f  %+5.1f%%\n", l.name, l.console, here, 100 * (here / l.console - 1));
        sum += std::abs(here / l.console - 1);
        n++;
    }
    printf("average difference %.1f%%\n", 100 * sum / n);
    return 0;
}
