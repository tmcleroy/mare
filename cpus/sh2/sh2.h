// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE, from satrecomp: https://github.com/tmcleroy/satrecomp
// One of the Saturn's two main CPUs (Hitachi SH7604, "SH-2") with the parts of its on-chip peripherals games
// use: the interrupt controller, the free-running timer, the divider and the DMA controller.
//
// The games' code runs as translated C++ (translators/sh2, native.h) that works on this state directly; the interpreter here runs
// what the build has no translation for, and takes interrupts. Both take the time the FPGA core takes (docs/ST-V-TIMING.md).
#pragma once

#include "cache.h"
#include "sh2_ops.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <algorithm>
#include <functional>

namespace mare {
class Archive;
} // namespace mare

namespace mare::stv::machine {

namespace types {
    using uint8 = uint8_t;
    using uint16 = uint16_t;
    using uint32 = uint32_t;
    using uint64 = uint64_t;
    using sint8 = int8_t;
    using sint16 = int16_t;
    using sint32 = int32_t;
    using sint64 = int64_t;
} // namespace types
using namespace types;

class Machine;
class SH2;

class SH2 {
public:
    enum BusUse : uint32 {
        kScuSide = 1,    // the access is to the SCU's side
        kPastWrites = 2, // ... where a read does not wait for writes the SCU still has to finish
        kWorkRam = 4,
        kWrite = 8,
    };

    SH2(Machine &machine, bool master);

    void Reset(bool hard);
    // Runs until `cycles` have been executed (m_cyclesExecuted starts at `spillover`); what was executed
    // ... and what the other CPU neither sees nor changes until `inside` (0: no further)
    uint64 Advance(uint64 cycles, uint64 spillover, uint64 inside = 0);
    bool IsMaster() const {
        return m_master;
    }
    // Translated code, from the PC on, until `until` cycles have been executed or something is the interpreter's to do. False: the
    // next instruction is (native.cpp)
    bool RunNative();
    // Going ahead of the other CPU (Machine::Run). An instruction the other can see, or that can see the other's work, runs only when it
    // is its turn; those that stay inside this CPU (registers, what its cache holds) run on, behind a copy of how it stood. If the other
    // then does something that would have reached it on the way, the copy is put back and it runs again, only as far as it had come.
    // `marks`: where in this stretch each instruction began (a stretch is mostly a sound sample's 600 or so clocks, some are many times
    // that; nobody looks back further than the last 4096). `events`: what is to be remembered of the few that waited or ended their turn
    std::array<uint32, 4096> marks;
    uint32 mark = 0; // (this stretch's instructions so far)
    struct Event {
        uint32 mark;  // the instruction
        uint32 over;  // while it waited for the bus, or one before it did, the other CPU ran up to here
        uint32 limit; // the turn it belongs to ends here, though the other CPU has run on since the turn began
        bool yielded; // it ended its turn
    };
    std::array<Event, 1024> events;
    uint32 event = 0;
    void Marked() { marks[++mark % 4096] = static_cast<uint32>(m_cyclesExecuted); }
    uint32 At(uint32 i) const { return marks[i % 4096]; }
    Event Of(uint32 i) const {
        uint32 e = event;
        while (e && events[e % 1024].mark > i) {
            e--;
        }
        Event result = events[e % 1024];
        if (result.mark != i) {
            result = {i, result.over, result.yielded ? 0 : result.limit, false};
        }
        return result;
    }
    // ... of the one that runs now
    Event &Now() {
        if (events[event % 1024].mark != mark) {
            const Event now = Of(mark);
            events[++event % 1024] = now;
        }
        return events[event % 1024];
    }
    uint32 AheadFrom() const { return m_ahead ? m_copy.mark : mark; }
    bool Ahead() const { return m_ahead; }
    // Nothing but the other CPU can stop this one: awake, and no timer's interrupt to come
    bool Steady() const { return !m_sleep && !(m_frt.TIER & 0x0E) && !(m_wdt.WTCSR & 0x20); }
    // Whether this CPU has read there since it went ahead
    bool HasRead(uint32 longWord) const {
        for (uint32 i = 0; i < m_readCount; i++) {
            if (m_read[i] == longWord) {
                return true;
            }
        }
        return false;
    }
    uint64 PutBack();
    void StartMarks(uint64 at) {
        mark = event = 0;
        marks[0] = static_cast<uint32>(at);
        events[0] = {};
    }
    void Forget() { m_latest = {}; }
    void Settle() { m_ahead = false; } // (what it ran ahead is as good as the rest)
    // Something else than the time stops this CPU: translated code looks no further than at that, and leaves (Advance and RunNative
    // see what it is)
    void Attend() { m_until = 0; }
    void ComeBack(); // (something of the other's is about to reach this CPU)
    void Shorten(uint64 shared) { // (the other CPU is not as far as it was)
        m_shared = std::min(m_shared, shared);
        m_until = std::min(m_until, m_shared);
    }
    // Instructions run, by how (not part of the state)
    struct Shares {
        uint64 native = 0, interpreted = 0;
    } shares;
#ifdef SH2_PART
    uint32 Sum() const; // (all of what decides what it does next)
#endif
    std::function<void(const SH2 &, uint16)> explore; // (called for each instruction interpreted: explore.h, in builds
    // with SH2_EXPLORE; there in all, so that translated code fits either)

    // An interrupt line from outside (the SCU for the master, the video timing for the slave): level 0 = none
    void SetExternalInterrupt(uint8 level, uint8 vector);
    void SetNMI();
    // The other CPU pulsed this one's timer input (a write to the MINIT / SINIT area)
    void TriggerInputCapture();
    // Ends this CPU's turn before its next instruction, so that the other CPU
    // can react to something this one just did
    void RequestYield();

    // --- state, as translated code works on it ---
    std::array<uint32, 16> R{};
    uint32 PC = 0, PR = 0, GBR = 0, VBR = 0;
    union {
        uint64 u64 = 0;
        struct {
            uint32 L, H;
        };
    } MAC;
    union {
        uint32 u32 = 0;
        struct {
            uint32 T : 1;
            uint32 S : 1;
            uint32 : 2;
            uint32 ILevel : 4;
            uint32 Q : 1;
            uint32 M : 1;
        };
    } SR;
    struct IntrFlags {
        bool pending = false; // an interrupt above the mask is waiting
        bool allow = true;    // false for the one instruction after ldc/lds/stc/sts, which hold interrupts off
    } m_intrFlags;
    bool m_delaySlot = false; // the next instruction is a branch's delay slot instruction
    uint32 m_delaySlotTarget = 0;
    uint64 m_cyclesExecuted = 0;
    bool m_sleep = false;
    uint8 m_standby = 0;      // the standby control register (bit 7: SLEEP stops the clock too)
    uint64 m_standbyLeft = 0; // asleep like that: the cycles the clock settles for once an NMI has started it again
    // Game code run at once from C++ (Guest::Call), in which no time passes for the rest of the machine: the
    // sound side is brought up to this CPU's time when that code reads the sound chip, so that it can answer
    unsigned m_syncCalls = 0;
    bool m_yieldRequest = false;

    struct {
        struct {
            uint8 level = 0, vector = 0, source = 0;
        } pending; // the interrupt that would be taken next
        uint8 externalLevel = 0, externalVector = 0;
        bool nmi = false;
        uint16 ICR = 0, IPRA = 0, IPRB = 0, VCRA = 0, VCRB = 0, VCRC = 0, VCRD = 0, VCRWDT = 0, VCRDIV = 0;
        uint32 VCRDMA[2] = {};
    } INTC;

    void SetupDelaySlot(uint32 target) {
        m_delaySlot = true;
        m_delaySlotTarget = target;
    }

    // Memory as the CPU sees it (work RAM, ROM, hardware, its own registers).
    // What an access costs this CPU beyond the instruction's own cycles: nothing for a line its cache holds,
    // else the wait for the bus and the access itself. A write goes on by itself; the next access waits for it.
    void TimeRead(uint32 address, unsigned size);
    void TimeWrite(uint32 address, unsigned size);
    void TimeFetch(uint32 pc) {
        pc &= ~3u;
        if (pc == m_fetched) { // (the long word it came with)
            return;
        }
        if (flat) {
            m_fetched = pc;
            return;
        }
        if (pc >> 29 == 0 && (m_cacheControl & CacheTags::kEnable) && Latest(pc)) [[likely]] {
            m_fetched = pc;
            return;
        }
        FetchWord(pc);
    }
    bool flat = false; // (Machine::SetFlat: no waits)
    static constexpr uint32 kFlatSide = 4; // (what an access to anything but RAM, ROM and the cartridge costs then)
    uint8 Read8(uint32 address);
    uint16 Read16(uint32 address);
    uint32 Read32(uint32 address);
    void Write8(uint32 address, uint8 value);
    void Write16(uint32 address, uint16 value);
    void Write32(uint32 address, uint32 value);

    // Works out INTC.pending and m_intrFlags.pending from every interrupt source
    void RecalcInterrupts();
    // Save states (runtime/state.h)
    void Serialize(Archive &ar);
    // A word of the program, at no cost
    uint16 Peek16(uint32 pc) const;

private:
    friend struct NativeRun; // (native.h)
    Machine &m_machine;
    const bool m_master;

    // --- on-chip peripherals ---
    struct {
        uint8 TIER = 0x01, FTCSR = 0, TCR = 0, TOCR = 0xE0;
        uint16 FRC = 0, OCRA = 0xFFFF, OCRB = 0xFFFF, FICR = 0;
        uint8 latch = 0;    // (the low byte of a 16-bit register, taken when the high byte is read or written)
        uint64 partial = 0; // cycles not yet counted
    } m_frt;
    // The watchdog timer: its counter, and in interval mode the interrupt when that overflows
    struct {
        uint8 WTCSR = 0x18, WTCNT = 0, RSTCSR = 0x1F;
        bool overflowRead = false; // the overflow flag was read as set (only then can it be cleared)
        uint64 partial = 0;        // cycles not yet counted
    } m_wdt;
    struct {
        uint32 DVSR = 0, DVDNT = 0, DVCR = 0, DVDNTH = 0, DVDNTL = 0, DVDNTUH = 0, DVDNTUL = 0;
        uint64 ready = 0; // the division going on is over then
    } m_divu;
    struct DmaChannel {
        uint32 source = 0, target = 0, count = 0, control = 0;
        uint8 request = 0; // DRCR
        bool over = false; // all of it is copied; the flag comes with the end of the last access
    } m_dma[2];
    uint32 m_dmaOperation = 0; // DMAOR
    bool m_dmaRunning = false, m_dmaHadBus = false; // a channel has something to copy; the last access was the DMA's
    bool m_untimed = false;                         // the DMA's own accesses, whose time is counted by the unit
    uint32 m_dmaNext = 0;                           // the channel whose turn it is
    uint64 m_dmaReady = 0;                          // when the next unit can begin
    uint64 m_busGranted = 0;                        // when the last access was given the bus
    uint8 m_cacheControl = 0;
    CacheTags m_cache;
    // The line of each set that was used last (0: not known): used again, nothing changes (not part of the state: Forget)
    std::array<uint32, 64> m_latest{};
    static uint32 Line(uint32 a) { return (a & 0x1FFFFFF0u) | 1; }
    bool Latest(uint32 a) const { return m_latest[a >> 4 & 63] == Line(a); }
    bool CacheHit(uint32 a) {
        if (Latest(a)) [[likely]] {
            return true;
        }
        if (m_cache.Hit(a)) {
            m_latest[a >> 4 & 63] = Line(a);
            return true;
        }
        return false;
    }
    bool CacheHolds(uint32 a) const { return Latest(a) || m_cache.Holds(a); }
    void CacheFill(uint32 a) {
        m_cache.Fill(a, m_cacheControl & CacheTags::kTwoWay);
        m_latest[a >> 4 & 63] = 0;
    }
    void CachePurge(uint32 a) {
        m_cache.PurgeLine(a);
        m_latest[a >> 4 & 63] = 0;
    }
    uint64 m_busFree = 0;                   // when this CPU's last bus access ends (Machine::Now()'s time)
    uint64 m_refresh = 0, m_refreshCount = 0; // when it next refreshes the work RAM, by its counter
    static constexpr uint64 kRefreshCycles = 5, kRefreshEvery = 216; // (as the BIOS sets it for every game)
    uint8 m_turn = 0;                       // what a read after its last access, a write, waits besides
    bool m_locked = false;                  // this access goes past the cache
    uint32 m_fetched = 1;                   // the long word its last instruction came from (two instructions in one fetch)
    uint64 m_productReady = 0;              // when the multiplier is done (Machine::Now()'s time)
    uint16 m_loaded = 0;                    // the register the last instruction loaded from memory (a bit), if it did
    uint64 m_timerSynced = 0; // the part of this time slice the timer has counted
    // (a time slice is an instruction: the timers are left until one of them would set a flag, or somebody looks)
    uint64 m_timerOwed = 0;   // the cycles of the slices before that they have not counted yet
    uint64 m_timerQuiet = 0;  // fewer than this many after they last counted set no flag
    std::array<uint8, 0x1000> m_cacheData{}; // (the cache's data array, which programs can use as memory)

    uint32 ReadRegister(uint32 address, unsigned size);
    void WriteRegister(uint32 address, unsigned size, uint32 value);
    bool Divide32(); // (false: overflow)
    // The divider answers nothing while it divides: whoever asks waits
    void DivideWait();
    bool Divide64();
    bool DmaWants(unsigned channel) const;
    void StartDma();
    void DmaUntil(uint64 now, bool access);
    void DmaUnit(DmaChannel &channel, uint64 start);
    void SyncTimer();
    void SettleTimer();
    void FetchWord(uint32 pc);
    // (going ahead)
    uint64 m_shared = 0, m_until = 0, m_private = 0; // until when it runs what the other sees; at all, now; what stays inside it (0: no further)
    bool m_ahead = false;
    uint32 m_readCount = 0;
    std::array<uint32, 16> m_read; // the long words of work RAM it read ahead
    struct Copy {
        std::array<uint32, 16> r;
        uint32 pc, pr, gbr, vbr, sr, delaySlotTarget, fetched, mark;
        uint64 mac, cycles, productReady, timerSynced, timerOwed, timerQuiet;
        decltype(m_frt) frt;
        decltype(m_wdt) wdt;
        decltype(m_divu) divu;
        CacheTags::Used used;
        Shares shares;
        uint16 loaded;
        bool delaySlot, allow;
    } m_copy;
    // Waiting in a loop (Again): how the CPU stood when it last began it anew, if it is still in the same turn
    struct Spin {
        uint32 pc = 0; // (0: nothing to go by)
        uint32 pr, gbr, vbr, sr, fetched, mark;
        uint16 loaded;
        std::array<uint32, 16> r;
        uint64 mac, cycles, productReady, busFree, touched, interpreted;
    } m_spin;
    uint64 m_touched = 0;   // reads and writes of its own registers and its cache, but for those that change nothing and find the same again
    bool m_flagsRead = false; // the timer's flags were read since
    void Again(uint32 pc);
    bool MayGoAhead() const;
    void CopyAhead();
    bool GoAhead() {
        if (m_cyclesExecuted >= m_private || !MayGoAhead()) {
            return false;
        }
        m_readCount = 0;
        CopyAhead();
        return true;
    }
    // (ahead: whether this instruction has to wait for its turn; `kOp`: as for Do; `kFetched`: whether it is fetched)
    template <int kOp, bool kFetched> bool Waits(Op op, uint32 pc, uint16 opcode, uint32 pcBase);
    bool Waits(uint32 pc, uint16 opcode, uint32 pcBase);
    bool FetchWaits(uint32 word) const {
        return word != m_fetched && !(word >> 29 > 1 || (word >> 29 == 0 && (m_cacheControl & CacheTags::kEnable) && CacheHolds(word)));
    }
    bool KeptRead(uint32 address);
    // A long word written that stays inside: to its divider, but for what has to do with its interrupt, and if that is off
    bool KeptWrite(uint32 a) const { return a >> 6 == 0xFFFFFF00u >> 6 && (a & 0x18) != 0x08 && !(m_divu.DVCR & 2); }
    void EndTurn();
    void EndSteady();
    void Reach(uint32 address);
    void WriteWatchdog(uint32 address, uint16 value);

    uint64 BusStart(uint32 use, uint32 length);
    void BusStays(uint64 cycles);
    uint64 BusAccess(uint64 &wanted, uint32 use, uint32 length);
    void EnterException(uint8 vector, uint32 returnAddress);
    void TakeInterrupt();
    void Execute(uint16 opcode);
    uint64 Interpret();
    void WriteSR(uint32 value);
    template <int kOp> void Do(Op op, uint16 opcode, uint32 pcBase); // (execute.h)
};

} // namespace mare::stv::machine
