// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The PlayStation's CPU core: a MIPS R3000A (LSI's CW33300) with a 4 KB instruction cache, 1 KB of scratchpad in place of
// a data cache, no memory management, and the GTE as coprocessor 2. This is the interpreter: the reference that
// translated code (native.h) is checked against, and what runs where there is none.
//
// Time: an instruction takes a clock. Loads, stores and the cache's lines share one bus. A load is waited for only by what
// uses its register, and by the next thing that needs the bus; stores go into a queue of four and the program runs on. The
// numbers are a real console's (a 7502, from the tests in RobertPeip's PSX repository, run on ours with
// tools/reference/zn-cpu), and the ways they fit together were checked against his PSX_MiSTer core.
#pragma once

#include "gte.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

namespace mare {

// What the CPU is connected to. Addresses are physical (the segment's bits taken off).
class R3000Bus {
public:
    virtual ~R3000Bus() = default;
    // size: 1, 2 or 4. Reads give the value in the low bits
    virtual uint32_t Read(uint32_t address, int size) = 0;
    virtual void Write(uint32_t address, uint32_t value, int size) = 0;
    // The parts outside the chip (ROM, sound, the maker's board), each at the speed the program set for it: false for the
    // chip's own registers. `access` is the clocks of the access alone, `recovery` what must pass before the next one of its
    // kind, `turn` (a write's) before a read
    struct External {
        int access = 0, recovery = 0, turn = 0;
    };
    virtual bool Outside(uint32_t address, int size, bool write, External &time) const = 0;
    // For a program that waits (waiting.cpp): whether reading this word of a chip's changes nothing, and what is read stays the same
    // until the board next does something or `end`, whichever is first. `value`: what is read now
    virtual bool Steady(uint32_t /*address*/, uint32_t & /*value*/, int64_t & /*end*/) const { return false; }
    // A word of program outside RAM
    virtual uint32_t Fetch(uint32_t address) = 0;
};

class R3000 {
public:
    explicit R3000(R3000Bus &bus)
        : m_bus(bus) {}

    void Reset();
    // Runs until `clock` reaches `until` (which the board may bring nearer while it runs)
    void Run();
    void Step();

    // The line from the interrupt controller
    // The board's clock rate changed (Slowdown: Off), between frames: `now` is the clock at the new rate, and `at` moves a time of the
    // board's to it. The CPU's own times (its pipeline's, the RAM's refresh) count its clocks, so they stay as far from now as they were;
    // DMA's hold on the bus is the board's. What the waiting loops learnt is forgotten (it is not the machine's state)
    template <typename At>
    void Retime(int64_t now, const At &at) {
        const int64_t by = now - clock;
        int64_t *times[kTimes];
        Times(times);
        for (int64_t *t : times) {
            *t += by;
        }
        m_refresh += by;
        m_taken = {at(m_taken.from), at(m_taken.end), std::max<int64_t>(1, at(m_taken.period)), std::max<int64_t>(1, at(m_taken.held))};
        until = at(until);
        clock = now;
        for (Loop &loop : m_loops) {
            loop = Loop{};
        }
        for (auto &idle : m_idle) {
            idle = {};
        }
        m_steady = 0;
        m_lastBack = 0;
        m_timing = {};
    }
    // The bus is another's (DMA's) from now until `end`: `held` clocks of every `period`. The program runs on in the cache and
    // the scratchpad, and waits when it needs the bus
    void TakeBus(int64_t end, int64_t period, int64_t held) {
        m_taken = {clock + 2, end, period, held}; // (what the program asks for at once still goes first)
        m_page = kNoPage;
    }
    // What a load pays for a page a store has left open (PageTurn)
    void SetPageTurn(int clocks) {
        m_pageTurn = clocks;
    }
    // The RAM is refreshed once every so many clocks, and is not to be had while it is. When is published (psx-spx, the RAM's
    // control register); for how long is not, and 5 clocks is what fits what is known: docs/ZN.md
    void SetRefresh(int64_t period) {
        m_refreshPeriod = period;
        m_refresh = clock + period;
    }
    void SetInterrupt(bool on) {
        cause = on ? cause | 0x400 : cause & ~0x400u;
    }
    // The program in RAM may be another from here on (one was loaded, or a state put back): translated code looks again
    void CodeChanged() {
        m_codeAge++;
    }
    static bool HasNative();
    // A word of the program, wherever it is
    uint32_t ProgramWord(uint32_t address) {
        const uint32_t at = address & 0x1FFFFFFF;
        uint32_t v = ~0u;
        if (at < ramWindow) {
            std::memcpy(&v, ram + (at & ramMask & ~3u), 4);
        } else if (at >= kRom && at < kRomEnd) {
            const bool was = m_busError;
            v = m_bus.Fetch(at & ~3u);
            m_busError = was;
        }
        return v;
    }
    static constexpr uint32_t kRom = 0x1F000000, kRomEnd = 0x1FD00000; // (where programs run that are not in RAM)
    // The clocks that went by in translated code, in the interpreter's stretches, and in its single steps (`steps`, how many): the last two are what is not translated
    struct {
        int64_t native = 0, interpreted = 0, stepped = 0, steps = 0;
    } shares;
    // Set by the bus when nothing answers
    void BusError() {
        m_busError = true;
    }

    uint32_t r[32] = {}, hi = 0, lo = 0;
    uint32_t pc = 0, next = 0; // the instruction to run and the one after it
    uint32_t status = 0, cause = 0, epc = 0, badAddress = 0;
    uint32_t debug[16] = {};   // coprocessor 0's breakpoint registers: kept, not acted on
    uint32_t cacheControl = 0; // 0xFFFE0130
    Gte gte;

    int64_t clock = 0, until = 0;

    // RAM, for the fast path: `ramWindow` is what is decoded, `ramMask` where it repeats
    uint8_t *ram = nullptr;
    uint32_t ramMask = 0, ramWindow = 0;
    uint8_t scratch[1024] = {};

    // (not `ram`, which is the board's)
    template <typename Ar>
    void Serialize(Ar &ar) {
        ar.Pod(r);
        ar.Pod(hi);
        ar.Pod(lo);
        ar.Pod(pc);
        ar.Pod(next);
        ar.Pod(status);
        ar.Pod(cause);
        ar.Pod(epc);
        ar.Pod(badAddress);
        ar.Pod(debug);
        ar.Pod(cacheControl);
        ar.Pod(gte);
        ar.Pod(clock);
        ar.Pod(until);
        ar.Pod(ramWindow);
        ar.Pod(scratch);
        ar.Pod(m_load.reg);
        ar.Pod(m_load.value);
        ar.Pod(m_nextLoad.reg);
        ar.Pod(m_nextLoad.value);
        ar.Pod(m_current);
        ar.Pod(m_inDelay);
        ar.Pod(m_branch);
        ar.Pod(m_busError);
        ar.Pod(m_mulDone);
        ar.Pod(m_gteDone);
        ar.Pod(m_line);
        ar.Pod(m_busFree);
        ar.Pod(m_outsideFree);
        ar.Pod(m_outsideEnd);
        ar.Pod(m_stores);
        ar.Pod(m_page);
        ar.Pod(m_loadReady);
        ar.Pod(m_loadReg);
        ar.Pod(m_loadAge);
        ar.Pod(m_loadChained);
        ar.Pod(m_gteWritten);
        ar.Pod(m_gteOld);
        ar.Pod(m_gteReg);
        ar.Pod(m_taken);
        ar.Pod(m_refresh);
        ar.Pod(m_refreshPeriod);
        ar.Pod(m_busRam);
        CodeChanged();
    }

private:
    friend struct NativeRun;
    enum Exception { kInterrupt = 0, kLoadAddress = 4, kStoreAddress = 5, kBusFetch = 6, kBusData = 7, kSyscall = 8, kBreak = 9, kReserved = 10, kUnusable = 11, kOverflow = 12 };

    void Raise(Exception code, int coprocessor = 0);
    void Set(int reg, uint32_t value) {
        r[reg] = value;
        r[0] = 0;
        if (m_loadReg == reg) {
            m_loadReg = 0; // (nobody waits for what was written over)
        }
        if (m_load.reg == reg) {
            m_load.reg = 0;
        }
    }
    void Delay(int reg, uint32_t value) { // a load: the register changes after the next instruction
        if (m_load.reg == reg) {
            m_load.reg = 0;
        }
        m_nextLoad = {reg, value};
        m_loadReg = 0; // (Load's callers set it after)
    }
    void Branch(bool taken, uint32_t target) {
        m_branch = true;
        if (taken) {
            m_back = target <= m_current;
            next = target;
        }
    }
    // A load that lands in `reg` (0: one that is waited for, the GTE's)
    template <int kSize>
    bool Load(uint32_t address, uint32_t &value, int reg);
    int64_t LoadTime(int64_t latency, int reg, int64_t from = 0, bool isRam = false);
    void StoreTime(uint32_t at, int size);
    void WaitLoad(uint32_t op);
    template <int kSize>
    void Store(uint32_t address, uint32_t value);
    uint32_t FetchWord();
    void FetchTime();
    uint32_t ReadControl(int reg) const;
    void WriteControl(int reg, uint32_t value);
    bool Interrupted() const {
        return (cause & status & 0xFF00) && (status & 1);
    }
    void WaitRom(uint32_t address);
    void Special(uint32_t op);
    void Coprocessor0(uint32_t op);
    void Coprocessor2(uint32_t op);
    void WaitGte(int more = 0) { // (what reads a register waits a clock more than the next command or a write does)
        if (clock < m_gteDone + more) {
            clock = m_gteDone + more;
        }
    }

    // Waiting loops: cpus/r3000/waiting.cpp. None of this is the machine's state (it is not saved): with it or without,
    // every clock is the same.
    static constexpr int kTimes = 12, kStores = 7, kLoops = 8, kLoopMost = 48, kRoundMost = 256, kLoopRest = 32;
    static constexpr int64_t kLongPast = 64;
    struct Loop {
        // the state at its branch back
        uint32_t pc = 0, r[32] = {}, hi = 0, lo = 0, page = 0, status = 0, cacheControl = 0, pendingValue = 0;
        int loadReg = 0, loadAge = 0, pendingReg = 0;
        bool loadChained = false, busRam = false;
        int64_t times[kTimes] = {}; // (from the clock)
        uint32_t moves = 0;         // which of them move on with each round (the others were over long before)
        // what a round reads: the program's words, and the others with what was in them
        int codes = 0, reads = 0;
        uint32_t codeAt[kLoopMost] = {}, code[kLoopMost] = {}, readAt[kLoopMost] = {}, read[kLoopMost] = {};
        // when it uses the bus, instruction by instruction from the branch's delay slot on
        struct Beat {
            uint8_t rs = 0, rt = 0, reads = 0, sets = 0; // the registers, which of them it waits for (1, 2), and what it writes
            enum Kind : uint8_t { kPlain, kLoad, kLoadScratch, kStore } kind = kPlain;
            uint8_t plain = 0; // how many from this one on only take their clock
            uint32_t to = 0;
        } beats[kLoopMost];
        bool chips = false;   // whether one of the words it reads is a chip's (R3000Bus::Steady)
        uint32_t counter = 0; // where the word is that it counts down, + 1 (0: none)
        int64_t takes = 0;    // the clocks of a round with no refresh of the RAM in it, nor DMA (0: none seen yet)
        // rounds with one: how many clocks and how many times round until the state is this again, by how long after the round's
        // last use of the RAM the refresh was due (0: not known yet)
        int64_t period = 0;
        uint16_t refreshTakes[kRoundMost] = {};
        uint8_t refreshRounds[kRoundMost] = {};
    };
    void Times(int64_t *(&at)[kTimes]) {
        int64_t *const all[kTimes] = {&m_mulDone, &m_gteDone, &m_busFree, &m_outsideFree, &m_outsideEnd, &m_loadReady, &m_gteWritten,
                                      &m_stores[0], &m_stores[1], &m_stores[2], &m_stores[3], &m_ramAsked};
        std::copy(all, all + kTimes, at);
    }
    bool RunFast();
    struct Units;
    bool RunNative(bool &ran);
    uint32_t FindUnit(uint32_t physical);
    uint32_t UnitSlot(uint32_t physical) const { // (RAM's words, then the ROMs')
        return physical >= kRom ? ((ramMask + 1) >> 2) + ((physical - kRom) >> 2) : (physical & ramMask) >> 2;
    }
    std::vector<uint32_t> m_unitAt, m_unitSeen, m_noUnit; // (native.cpp: by word of RAM, by unit, by word)
    std::vector<uint8_t> m_unitWhole; // (by unit: m_unitAt and m_codeNear have all its words, no other written over any since)
    uint32_t m_codeAge = 1;
    uint8_t m_codeNear[1 << 15] = {}; // whether a unit that ran has words there, by address >> 8
    bool m_raised = false; // (an exception, for translated code to see)
    void LoopedBack();
    bool Learn();
    void Wait(Loop &loop);
    void Pass(Loop &loop);
    bool Round(const Loop &loop);
    bool At(const Loop &loop);
    bool InStep(const Loop &loop);
    uint32_t CountsDown() const;
    uint8_t *Memory(uint32_t at) { // RAM or the scratchpad (null: neither)
        return at < ramWindow ? ram + (at & ramMask) : at - 0x1F800000 < 0x400 ? scratch + (at & 0x3FC) : nullptr;
    }
    Loop m_loops[kLoops];
    struct { // branches back whose round is none to keep: not looked at again for as many times
        uint32_t pc = 0;
        int rest = 0;
    } m_idle[kLoops];
    int64_t m_steady = 0; // (At's: until when what the loop reads of a chip's stays as it is)
    bool m_back = false;
    uint32_t m_lastBack = 0, m_lastR[32] = {}; // the branch back before, and the registers at it
    struct { // a round with a refresh being timed
        Loop *loop = nullptr;
        int64_t clock = 0, refresh = 0;
        uint32_t count = 0;
        int due = 0;
    } m_timing;
    int64_t m_ramAsked = 0; // when the RAM was last asked for

    struct Pending {
        int reg = 0;
        uint32_t value = 0;
    };

    R3000Bus &m_bus;
    Pending m_load, m_nextLoad;
    uint32_t m_current = 0; // the instruction running
    bool m_inDelay = false, m_branch = false, m_busError = false;
    int64_t m_mulDone = 0, m_gteDone = 0;
    int64_t m_busFree = 0;                       // when the bus takes the next load, store or line
    struct Taken {
        int64_t from = 0, end = 0, period = 1, held = 1;
    };
    Taken m_taken;
    int64_t BusAt(int64_t at) const { // the first time from `at` on that the bus is not DMA's
        if (at < m_taken.end) {
            const int64_t into = (at - m_taken.from) % m_taken.period;
            if (at >= m_taken.from && into < m_taken.held) {
                return std::min(m_taken.end, at + m_taken.held - into);
            }
        }
        return at;
    }
    // The same for the RAM, after a refresh that was due: it begins when the RAM is let go
    int64_t RamAt(int64_t at) {
        at = BusAt(at);
        m_ramAsked = at;
        if (at >= m_refresh) {
            const int64_t due = at - (at - m_refresh) % m_refreshPeriod;
            m_refresh = due + m_refreshPeriod;
            at = std::max(at, (m_busRam ? std::max(due, m_busFree) : due) + kRefresh);
        }
        m_busRam = true;
        return at;
    }
    static constexpr int64_t kRefresh = 5;
    int64_t m_refresh = 256, m_refreshPeriod = 256; // when the next is due
    bool m_busRam = false;                          // the last to have the bus was the RAM
    int64_t m_outsideFree = 0, m_outsideEnd = 0; // when the parts outside may be asked again, and when the last write to them ended
    int64_t m_stores[4] = {};                    // when the last four stores are on the bus
    uint32_t m_page = kNoPage;                   // the page of RAM open for writing
    static constexpr uint32_t kNoPage = 0xFFFFFFFF;
    // A load from another page than the one stores have left open waits for that to be closed: the three clocks a store to another
    // page takes longer. No console's times cover it; two games' real boards show it, and another's that a processor at 50 MHz waits one
    // (docs/ZN.md, "A load behind a store")
    int m_pageTurn = 3; // (the board's, not kept in a state)
    int PageTurn(uint32_t from) const {
        return m_page != kNoPage && m_page != from >> 10 ? m_pageTurn : 0;
    }
    // LoadTime and StoreTime for the RAM, for what keeps the clock (`now`) and the load on its way (`waits`) to itself
    void RamLoad(int64_t &now, int waits, int &age, int reg, uint32_t from) {
        const int turn = PageTurn(from);
        const int64_t begun = now - 1, free = m_busFree;
        m_loadChained = free > begun && waits && waits != reg;
        const int64_t got = RamAt(std::max(begun, free + (waits && waits == reg ? 1 : 0)));
        m_busFree = got + 6 + turn;
        m_loadReady = got + 9 + turn;
        age = 0;
        m_page = kNoPage;
        now = reg ? got + 3 : got + 7 + turn;
    }
    // A program may change its own code and not empty the cache for it (Shikigami no Shiro its exception vector): seen here
    void Stored(uint32_t to) {
        if (m_codeNear[(to & ramMask) >> 8 & (sizeof m_codeNear - 1)]) {
            StoredByCode(to);
        }
    }
    void StoredByCode(uint32_t to);
    void RamStore(int64_t &now, int waits, uint32_t to) { // (the word is in the RAM already)
        Stored(to);
        const int64_t free = m_busFree;
        if (waits && free > now - 1) {
            now = free + 1;
        }
        const int64_t start = RamAt(std::max(now - 1, free));
        const uint32_t page = to >> 10;
        const int64_t end = start + (m_page == page ? 2 : m_page == kNoPage ? 3 : 6);
        m_page = page;
        m_busFree = end;
        if (m_stores[1] >= now) {
            now = m_stores[1] + 2;
        }
        m_stores[0] = m_stores[1];
        m_stores[1] = m_stores[2];
        m_stores[2] = m_stores[3];
        m_stores[3] = end;
    }
    // WaitLoad: which of rs (1) and rt (2) an instruction waits for, by its first six bits
    static constexpr uint8_t kReads[64] = {3, 1, 0, 0, 3, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                           1, 1, 3, 1, 1, 1, 3, 1, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1};
    void WaitFor(int64_t &now, int &waits, int &age, int rs, int rt, uint8_t reads) {
        if (age++) {
            if (now >= m_loadReady) {
                waits = 0;
            } else if (((reads & 1) && rs == waits) || ((reads & 2) && rt == waits)) {
                now = std::max(now, m_loadReady - (age == 2 && !m_loadChained ? 1 : 0));
                waits = 0;
            }
        }
    }
    int64_t m_loadReady = 0; // when the load on its way is there, for an instruction that uses its register
    int m_loadReg = 0, m_loadAge = 0;
    bool m_loadChained = false;
    int64_t m_gteWritten = 0; // the GTE's register last written (32 up: control), and what is read from it for two clocks more
    uint32_t m_gteOld = 0;
    int m_gteReg = -1;
    uint32_t m_line[256] = {}; // the cache's tags: the line's address | the words valid (bits 0-3)
};

} // namespace mare
