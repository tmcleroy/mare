// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE, from satrecomp: https://github.com/tmcleroy/satrecomp
#include "sh2.h"
#include "execute.h"
#include "sh2_timing.h"

#include "../../boards/stv/machine.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace mare::stv::machine {

Op g_opKinds[0x10000];
OpTiming g_opTiming[0x10000];

namespace {
    const bool g_tablesBuilt = [] {
        for (uint32 opcode = 0; opcode < 0x10000; opcode++) {
            Op kind = Op::Illegal;
            for (const OpPattern &pattern : kOpPatterns) {
                if ((opcode & pattern.mask) == pattern.match) {
                    kind = pattern.op;
                    break;
                }
            }
            g_opKinds[opcode] = kind;
            g_opTiming[opcode] = TimingOf(kind, opcode);
            g_opTiming[opcode].jump = IsJump(kind);
        }
        return true;
    }();

    uint16 Get16(const uint8 *p) {
        return static_cast<uint16>((p[0] << 8) | p[1]);
    }
    uint32 Get32(const uint8 *p) {
        return (static_cast<uint32>(p[0]) << 24) | (static_cast<uint32>(p[1]) << 16) | (static_cast<uint32>(p[2]) << 8) | p[3];
    }
    void Put16(uint8 *p, uint16 v) {
        p[0] = static_cast<uint8>(v >> 8);
        p[1] = static_cast<uint8>(v);
    }
    void Put32(uint8 *p, uint32 v) {
        p[0] = static_cast<uint8>(v >> 24);
        p[1] = static_cast<uint8>(v >> 16);
        p[2] = static_cast<uint8>(v >> 8);
        p[3] = static_cast<uint8>(v);
    }
    // Interrupt sources, in the order they win between equal levels
    enum : uint8 { kSourceNone, kSourceNMI, kSourceExternal, kSourceDivider, kSourceDma0, kSourceDma1, kSourceCapture, kSourceCompare, kSourceOverflow, kSourceWatchdog };
} // namespace

SH2::SH2(Machine &machine, bool master)
    : m_machine(machine)
    , m_master(master) {
    (void)g_tablesBuilt;
}

void SH2::Reset(bool hard) {
    (void)hard;
    R.fill(0);
    PR = GBR = VBR = 0;
    MAC.u64 = 0;
    SR.u32 = 0;
    SR.ILevel = 15;
    m_intrFlags = {};
    m_delaySlot = false;
    m_delaySlotTarget = 0;
    m_cyclesExecuted = 0;
    m_sleep = m_yieldRequest = m_ahead = false;
    INTC = {};
    m_frt = {};
    m_standby = 0;
    m_standbyLeft = 0;
    m_wdt = {};
    m_timerOwed = m_timerQuiet = 0;
    m_divu = {};
    m_dma[0] = m_dma[1] = {};
    m_dmaOperation = 0;
    m_dmaRunning = m_dmaHadBus = m_untimed = false;
    m_dmaReady = m_busGranted = 0;
    m_dmaNext = 0;
    m_cacheControl = 0;
    m_cache.PurgeAll();
    Forget();
    m_busFree = 0;
    m_refresh = m_refreshCount = m_master ? 0 : kRefreshEvery / 2;
    m_turn = 0;
    m_locked = false;
    m_productReady = 0;
    m_fetched = 1;
    m_loaded = 0;
    // (the reset vector: PC and the stack pointer from the first two entries of the table in ROM)
    PC = Read32(0x00000000);
    R[15] = Read32(0x00000004);
}

// ---------------------------------------------------------------------------------------------------------
// Memory

// Bus timing. The figures are cycles measured on the FPGA core with a program made for it (tools/reference/stv/
// timing_rom.py; docs/ST-V-TIMING.md). A read keeps the CPU until it is answered; a write goes on by itself, and
// the next access waits for it. Writes to the SCU's side (cartridge, video, sound) leave the CPUs' bus early and
// are finished by the SCU, which takes nothing else until then.
namespace {
    struct AreaCost {
        uint8 read16, read32, line, write16, write32; // on the CPUs' bus
        uint8 behind16 = 0, behind32 = 0;             // a write on the SCU's side: how long that is busy
        uint8 use = 0;                                // SH2::BusUse
    };
    constexpr AreaCost kRamHigh{7, 7, 7, 4, 4, 0, 0, SH2::kWorkRam};
    constexpr AreaCost kRamLow{7, 14, 57, 7, 14};
    constexpr AreaCost kRom{8, 16, 65, 8, 16}; // (SMPC, backup RAM and the ST-V's own inputs and outputs as well)
    // (the cartridge's side, by the waits the program has set there: Machine::CartridgeWaits. A long word is two reads)
    constexpr auto kCart = [] {
        std::array<AreaCost, 16> costs{};
        for (uint32 waits = 0; waits < 16; waits++) {
            const uint8 read = static_cast<uint8>(20 + (waits * 25 + 6) / 12), write = static_cast<uint8>(9 + waits);
            costs[waits] = {read, read, static_cast<uint8>(read * 4), 3, 3, write, read, SH2::kScuSide | SH2::kPastWrites};
        }
        return costs;
    }();
    constexpr AreaCost kNoDisc{10, 10, 40, 3, 3, 6, 10, SH2::kScuSide | SH2::kPastWrites}; // (a Saturn's CD block: nobody there)
    constexpr AreaCost kSound{47, 47, 188, 3, 3, 19, 33, SH2::kScuSide};
    constexpr AreaCost kVdp1Memory{29, 29, 116, 3, 3, 11, 12, SH2::kScuSide};
    constexpr AreaCost kVdp1Registers{25, 25, 100, 3, 3, 11, 12, SH2::kScuSide};
    constexpr AreaCost kVdp2{39, 39, 156, 3, 3, 5, 6, SH2::kScuSide};
    constexpr AreaCost kColors{19, 19, 76, 3, 3, 5, 6, SH2::kScuSide};
    constexpr AreaCost kVdp1Picture{27, 27, 108, 3, 3, 11, 12, SH2::kScuSide};
    constexpr uint64 kVramAsk = 20; // a read of the video RAM: from its start until the VDP2 looks for a free dot
    constexpr AreaCost kScu{7, 7, 28, 4, 4};

    const AreaCost &CostOf(const Machine &machine, uint32 a) {
        a &= 0x07FFFFFFu;
        if (a >= 0x06000000u) {
            return kRamHigh;
        }
        if (a < 0x02000000u) {
            return a >= 0x00200000u && a < 0x00400000u ? kRamLow : kRom;
        }
        if (a < 0x05A00000u) {
            return a >= 0x05800000u ? kNoDisc : kCart[machine.CartridgeWaits(a)];
        }
        switch (a >> 19) {
        case 0x05A00000u >> 19: case 0x05A80000u >> 19: case 0x05B00000u >> 19: case 0x05B80000u >> 19: return kSound;
        case 0x05C00000u >> 19: return kVdp1Memory;
        case 0x05C80000u >> 19: return kVdp1Picture;
        case 0x05D00000u >> 19: case 0x05D80000u >> 19: return kVdp1Registers;
        case 0x05F00000u >> 19: return kColors;
        default: return a >= 0x05FE0000u ? kScu : kVdp2;
        }
    }
} // namespace

// When this CPU has the bus for an access, and how long it keeps it. A read waits for it; a write waits only for the CPU's
// last access to be over: it goes on by itself, whatever it waits for
uint64 SH2::BusStart(uint32 use, uint32 length) {
    const uint64 now = m_machine.Now() + m_cyclesExecuted;
    if (m_dmaRunning) [[unlikely]] {
        DmaUntil(now, true);
    }
    uint64 wanted = std::max(now, m_busFree);
    const uint64 at = BusAccess(wanted, use, length);
    m_cyclesExecuted += (use & kWrite ? wanted : at) - now;
    return at;
}

// The same for either of the bus' users, the CPU itself and its DMA. `wanted`: from when; changed to when it asked
uint64 SH2::BusAccess(uint64 &wanted, uint32 use, uint32 length) {
    const bool write = use & kWrite;
    wanted = m_machine.BusFrom(wanted, false);
    // (Each CPU refreshes the work RAM, five cycles of the bus every 216: while it has the bus and no use for it, or right
    // behind an access to that RAM; otherwise the refresh stays due.)
    uint32 before = 0, behind = 0;
    if (wanted >= m_refresh) {
        const uint64 from = std::max(m_refresh, m_busFree);
        if (from < wanted && m_machine.BusIsFor(*this, from)) {
            before = m_master ? static_cast<uint32>(from + kRefreshCycles > wanted ? from + kRefreshCycles - wanted : 0) : kRefreshCycles;
            m_refresh = 0;
        } else if (use & kWorkRam) {
            behind = kRefreshCycles;
            m_refresh = 0;
        }
        if (!m_refresh) {
            m_refresh = m_refreshCount += ((wanted - m_refreshCount) / kRefreshEvery + 1) * kRefreshEvery;
        }
    }
    m_busGranted = m_machine.BusBetweenCpus(*this, wanted, before + length + behind, write, use & kScuSide);
    const uint64 at = m_machine.BusFrom(m_busGranted + before, use & kScuSide, !(use & kPastWrites) || write, write);
    m_busFree = at + length + behind;
    m_machine.BusTaken(*this, m_busGranted, m_busFree, write && !behind);
    return at;
}

// The access just made takes this much longer
void SH2::BusStays(uint64 cycles) {
    m_busFree += cycles;
    m_cyclesExecuted += cycles;
    m_machine.BusKept(*this, m_busFree);
}

void SH2::TimeRead(uint32 a, unsigned size) {
    if (m_untimed) [[unlikely]] {
        return;
    }
    const uint32 space = a >> 29;
    if (space > 1) {
        if (space == 7) {
            m_cyclesExecuted += (a & 0x1FF) != 0x92; // (a register of the CPU itself; the cache's own answers at once)
        } else if (space == 2) {
            CachePurge(a);
        }
        if (a == 0xFFFFFE11u) {
            m_flagsRead = true;
        } else {
            m_touched += space != 6;
        }
        return;
    }
    if (flat) {
        if ((a & 0x07FFFFFFu) - 0x05800000u < 0x00800000u) {
            m_cyclesExecuted += kFlatSide;
            if (m_syncCalls && (a & 0x07E00000u) == 0x05A00000u) [[unlikely]] {
                m_machine.SoundCatchUp(m_cyclesExecuted);
            }
        }
        return;
    }
    const AreaCost &cost = CostOf(m_machine, a);
    uint32 wait = size == 4 ? cost.read32 : cost.read16;
    if (space == 0 && (m_cacheControl & CacheTags::kEnable) && !m_locked) {
        if (CacheHit(a)) {
            return;
        }
        wait = cost.line;
        if (!(m_cacheControl & CacheTags::kNoDataFill)) {
            CacheFill(a);
        }
    }
    m_busFree += m_turn - (m_turn && (cost.use & kScuSide)); // (the bus turns round)
    m_turn = 0;
    const uint64 at = BusStart(cost.use, wait - ((cost.use & kScuSide) != 0));
    if (&cost == &kVdp2 && m_machine.VramShared(a)) {
        const uint64 asked = at + kVramAsk;
        BusStays(m_machine.VramFrom(m_machine.Vdp2Free(at) + kVramAsk, a) - asked);
    }
    m_cyclesExecuted += wait;
    if (m_syncCalls && (a & 0x07E00000u) == 0x05A00000u) [[unlikely]] {
        m_machine.SoundCatchUp(m_cyclesExecuted);
    }
}

void SH2::TimeWrite(uint32 a, unsigned size) {
    if (m_untimed) [[unlikely]] {
        return;
    }
    const uint32 space = a >> 29;
    if (space > 1) {
        m_touched++;
        if (space == 2) {
            CachePurge(a);
        }
        return;
    }
    if (flat) {
        m_cyclesExecuted += (a & 0x07FFFFFFu) - 0x05800000u < 0x00800000u ? kFlatSide : 0;
        return;
    }
    const AreaCost &cost = CostOf(m_machine, a);
    if (space == 0 && (m_cacheControl & CacheTags::kEnable)) {
        CacheHit(a); // (written through; the line counts as used)
    }
    const uint32 length = size == 4 ? cost.write32 : cost.write16;
    const uint64 at = BusStart(cost.use | kWrite, length);
    m_turn = cost.use & kScuSide ? 2 : &cost == &kRamHigh ? 0 : 1; // (before a read)
    if (cost.use & kScuSide) {
        m_machine.ScuWriting(at, a, size == 4 ? cost.behind32 : cost.behind16, &cost == &kVdp2 || &cost == &kColors, &cost == &kVdp2);
    }
}

void SH2::FetchWord(uint32 pc) {
    m_fetched = pc;
    const uint32 space = pc >> 29;
    if (space > 1) {
        return;
    }
    const bool cached = space == 0 && (m_cacheControl & CacheTags::kEnable);
    if (cached && CacheHit(pc)) {
        return;
    }
    const AreaCost &cost = CostOf(m_machine, pc);
    uint32 wait = cost.read32;
    if (cached) {
        wait = cost.line;
        if (!(m_cacheControl & CacheTags::kNoCodeFill)) {
            CacheFill(pc);
        }
    }
    BusStart(cost.use, wait - ((cost.use & kScuSide) != 0));
    m_cyclesExecuted += wait;
}

uint8 SH2::Read8(uint32 a) {
    TimeRead(a, 1);
    if ((a & 0xC6000000u) == 0x06000000u) [[likely]] {
        return m_machine.ramHigh[a & 0xFFFFFu];
    }
    switch (a >> 29) {
    case 0: case 1: case 2: return m_machine.BusRead8(a & 0x07FFFFFFu);
    case 6: return m_cacheData[a & 0xFFF];
    case 7: return a >= 0xFFFFFE00u ? static_cast<uint8>(ReadRegister(a & 0x1FF, 1)) : 0;
    default: return 0;
    }
}
uint16 SH2::Read16(uint32 a) {
    a &= ~1u;
    TimeRead(a, 2);
    if ((a & 0xC6000000u) == 0x06000000u) [[likely]] {
        return Get16(&m_machine.ramHigh[a & 0xFFFFFu]);
    }
    switch (a >> 29) {
    case 0: case 1: case 2: return m_machine.BusRead16(a & 0x07FFFFFFu);
    case 6: return Get16(&m_cacheData[a & 0xFFE]);
    case 7: return a >= 0xFFFFFE00u ? static_cast<uint16>(ReadRegister(a & 0x1FF, 2)) : 0;
    default: return 0;
    }
}
uint32 SH2::Read32(uint32 a) {
    a &= ~3u;
    TimeRead(a, 4);
    if ((a & 0xC6000000u) == 0x06000000u) [[likely]] {
        return Get32(&m_machine.ramHigh[a & 0xFFFFFu]);
    }
    switch (a >> 29) {
    case 0: case 1: case 2: return m_machine.BusRead32(a & 0x07FFFFFFu);
    case 6: return Get32(&m_cacheData[a & 0xFFC]);
    case 7: return a >= 0xFFFFFE00u ? ReadRegister(a & 0x1FF, 4) : 0;
    default: return 0;
    }
}
void SH2::Write8(uint32 a, uint8 v) {
    TimeWrite(a, 1);
    Reach(a);
    if ((a & 0xC6000000u) == 0x06000000u) [[likely]] {
        uint8 *p = &m_machine.ramHigh[a & 0xFFFFFu];
        *p = v;
        m_machine.code.Note(a & 0xFFFFFu);
        return;
    }
    switch (a >> 29) {
    case 0: case 1: m_machine.BusWrite8(a & 0x07FFFFFFu, v); break;
    case 2: break; // (the cache's associative purge area: a write there drops a line from the cache; there is no cache here)
    case 6: m_cacheData[a & 0xFFF] = v; break;
    case 7:
        if (a >= 0xFFFFFE00u) {
            WriteRegister(a & 0x1FF, 1, v);
        }
        break;
    default: break;
    }
}
void SH2::Write16(uint32 a, uint16 v) {
    a &= ~1u;
    TimeWrite(a, 2);
    Reach(a);
    if ((a & 0xC6000000u) == 0x06000000u) [[likely]] {
        uint8 *p = &m_machine.ramHigh[a & 0xFFFFFu];
        Put16(p, v);
        m_machine.code.Note(a & 0xFFFFFu);
        return;
    }
    switch (a >> 29) {
    case 0: case 1: m_machine.BusWrite16(a & 0x07FFFFFFu, v); break;
    case 2: break; // (the cache's associative purge area: a write there drops a line from the cache; there is no cache here)
    case 6: Put16(&m_cacheData[a & 0xFFE], v); break;
    case 7:
        if (a >= 0xFFFFFE00u) {
            WriteRegister(a & 0x1FF, 2, v);
        }
        break;
    default: break;
    }
}
void SH2::Write32(uint32 a, uint32 v) {
    a &= ~3u;
    TimeWrite(a, 4);
    Reach(a);
    if ((a & 0xC6000000u) == 0x06000000u) [[likely]] {
        uint8 *p = &m_machine.ramHigh[a & 0xFFFFFu];
        Put32(p, v);
        m_machine.code.Note(a & 0xFFFFFu);
        return;
    }
    switch (a >> 29) {
    case 0: case 1: m_machine.BusWrite32(a & 0x07FFFFFFu, v); break;
    case 2: break; // (the cache's associative purge area: a write there drops a line from the cache; there is no cache here)
    case 6: Put32(&m_cacheData[a & 0xFFC], v); break;
    case 7:
        if (a >= 0xFFFFFE00u) {
            WriteRegister(a & 0x1FF, 4, v);
        }
        break;
    default: break;
    }
}

// ---------------------------------------------------------------------------------------------------------
// On-chip peripherals (addresses 0xFFFFFE00-0xFFFFFFFF; `address` is the low 9 bits)

// The free-running timer counts up every 8, 32 or 128 cycles; compare matches and overflow set flags
void SH2::SyncTimer() {
    const uint64 elapsed = m_timerOwed + (m_cyclesExecuted > m_timerSynced ? m_cyclesExecuted - m_timerSynced : 0);
    m_timerOwed = 0;
    m_timerSynced = std::max(m_timerSynced, m_cyclesExecuted);
    if (!elapsed) {
        return;
    }
    static constexpr unsigned kShift[4] = {3, 5, 7, 3};
    const unsigned shift = kShift[m_frt.TCR & 3];
    m_frt.partial += elapsed;
    m_timerQuiet = 0;
    if (m_wdt.WTCSR & 0x20) { // the watchdog timer counts too
        static constexpr unsigned kWatchdogShift[8] = {1, 6, 7, 8, 9, 10, 12, 13};
        const unsigned watchdogShift = kWatchdogShift[m_wdt.WTCSR & 7];
        m_wdt.partial += elapsed;
        const uint64 count = m_wdt.WTCNT + (m_wdt.partial >> watchdogShift);
        m_wdt.partial &= (1ull << watchdogShift) - 1;
        m_wdt.WTCNT = static_cast<uint8>(count);
        if (count > 0xFF) {
            if (m_wdt.WTCSR & 0x40) {
                m_wdt.RSTCSR |= 0x80; // (watchdog mode: the reset it could ask for is not done)
            } else if (!(m_wdt.WTCSR & 0x80)) {
                m_wdt.WTCSR |= 0x80; // interval mode: the interrupt, until the flag is cleared
                RecalcInterrupts();
            }
        }
    }
    const uint64 ticks = m_frt.partial >> shift;
    m_frt.partial &= (1ull << shift) - 1;
    // (when the next flag can be set: the free-running timer at a compare value above it or past its end, the watchdog past its)
    const auto quiet = [&] {
        uint32 to = 0x10000;
        for (const uint32 compare : {m_frt.OCRA, m_frt.OCRB}) {
            to = compare > m_frt.FRC ? std::min(to, compare) : to;
        }
        m_timerQuiet = (static_cast<uint64>(to - m_frt.FRC) << shift) - m_frt.partial;
        if (m_wdt.WTCSR & 0x20) {
            static constexpr unsigned kWatchdogShift[8] = {1, 6, 7, 8, 9, 10, 12, 13};
            m_timerQuiet = std::min(m_timerQuiet, (static_cast<uint64>(0x100 - m_wdt.WTCNT) << kWatchdogShift[m_wdt.WTCSR & 7]) - m_wdt.partial);
        }
    };
    if (!ticks) {
        quiet();
        return;
    }
    const uint64 before = m_frt.FRC, after = before + ticks;
    uint8 flags = 0;
    if (before < m_frt.OCRA && after >= m_frt.OCRA) {
        flags |= 0x08;
    }
    if (before < m_frt.OCRB && after >= m_frt.OCRB) {
        flags |= 0x04;
    }
    if (after > 0xFFFF) {
        flags |= 0x02;
    }
    m_frt.FRC = static_cast<uint16>(after);
    if ((flags & 0x08) && (m_frt.FTCSR & 0x01)) {
        m_frt.FRC = static_cast<uint16>(after - m_frt.OCRA); // (cleared at the compare match)
    }
    if (flags & ~m_frt.FTCSR) {
        m_frt.FTCSR |= flags;
        if (flags & m_frt.TIER) {
            RecalcInterrupts();
        }
    }
    quiet();
}

// What the timers were owed when this time slice began, before something they count by changes: no flag is set by it. They
// count again at the slice's end
void SH2::SettleTimer() {
    const uint64 executed = m_cyclesExecuted;
    m_cyclesExecuted = m_timerSynced;
    SyncTimer();
    m_cyclesExecuted = executed;
    m_timerQuiet = 0;
}

// The watchdog timer's registers take words only, with a key in the high byte that says which register
void SH2::WriteWatchdog(uint32 address, uint16 value) {
    EndSteady();
    const uint8 key = static_cast<uint8>(value >> 8), byte = static_cast<uint8>(value);
    SyncTimer();
    m_timerQuiet = 0;
    if (address == 0x80) {
        if (key == 0xA5) { // control and status
            uint8 overflow = m_wdt.WTCSR & 0x80;
            if (!(byte & 0x80) && m_wdt.overflowRead) {
                overflow = 0;
            }
            m_wdt.WTCSR = static_cast<uint8>(overflow | (byte & 0x67) | 0x18);
            if (!(byte & 0x20)) { // (stopped: the counter and the flag are cleared)
                m_wdt.WTCSR &= 0x7F;
                m_wdt.WTCNT = 0;
                m_wdt.partial = 0;
            }
            if (!(m_wdt.WTCSR & 0x80)) {
                m_wdt.overflowRead = false;
            }
            RecalcInterrupts();
        } else if (key == 0x5A && (m_wdt.WTCSR & 0x20)) { // the counter
            m_wdt.WTCNT = byte;
        }
    } else if (address == 0x82) {
        if (key == 0xA5) {
            if (!(byte & 0x80)) {
                m_wdt.RSTCSR &= 0x7F;
            }
        } else if (key == 0x5A) {
            m_wdt.RSTCSR = static_cast<uint8>((m_wdt.RSTCSR & 0x80) | (byte & 0x60) | 0x1F);
        }
    }
}

void SH2::TriggerInputCapture() {
    ComeBack();
    SyncTimer();
    m_frt.FICR = m_frt.FRC;
    m_frt.FTCSR |= 0x80;
    RecalcInterrupts();
}

uint32 SH2::ReadRegister(uint32 address, unsigned size) {
    if (address < 0x100) {
        if (size > 1) { // (the registers down here are bytes, or words read a byte at a time)
            uint32 value = 0;
            for (unsigned i = 0; i < size; i++) {
                value = (value << 8) | ReadRegister(address + i, 1);
            }
            return value;
        }
        switch (address) {
        case 0x10: return m_frt.TIER;
        case 0x11: SyncTimer(); return m_frt.FTCSR;
        case 0x12: SyncTimer(); m_frt.latch = static_cast<uint8>(m_frt.FRC); return m_frt.FRC >> 8;
        case 0x13: return m_frt.latch;
        case 0x14: return ((m_frt.TOCR & 0x10) ? m_frt.OCRB : m_frt.OCRA) >> 8;
        case 0x15: return ((m_frt.TOCR & 0x10) ? m_frt.OCRB : m_frt.OCRA) & 0xFF;
        case 0x16: return m_frt.TCR;
        case 0x17: return m_frt.TOCR;
        case 0x18: m_frt.latch = static_cast<uint8>(m_frt.FICR); return m_frt.FICR >> 8;
        case 0x19: return m_frt.latch;
        case 0x60: return INTC.IPRB >> 8;
        case 0x61: return INTC.IPRB & 0xFF;
        case 0x62: return INTC.VCRA >> 8;
        case 0x63: return INTC.VCRA & 0xFF;
        case 0x64: return INTC.VCRB >> 8;
        case 0x65: return INTC.VCRB & 0xFF;
        case 0x66: return INTC.VCRC >> 8;
        case 0x67: return INTC.VCRC & 0xFF;
        case 0x68: return INTC.VCRD >> 8;
        case 0x69: return INTC.VCRD & 0xFF;
        case 0x71: return m_dma[0].request;
        case 0x72: return m_dma[1].request;
        case 0x80:
            SyncTimer();
            m_wdt.overflowRead = (m_wdt.WTCSR & 0x80) != 0;
            return m_wdt.WTCSR;
        case 0x81: SyncTimer(); return m_wdt.WTCNT;
        case 0x83: return m_wdt.RSTCSR;
        case 0x91: return m_standby;
        case 0x92: return m_cacheControl;
        case 0xE0: return INTC.ICR >> 8;
        case 0xE1: return INTC.ICR & 0xFF;
        case 0xE2: return INTC.IPRA >> 8;
        case 0xE3: return INTC.IPRA & 0xFF;
        case 0xE4: return INTC.VCRWDT >> 8;
        case 0xE5: return INTC.VCRWDT & 0xFF;
        default: return 0;
        }
    }
    uint32 value = 0;
    if (address < 0x140) {
        DivideWait();
    }
    switch (address & 0x1FC) {
    case 0x100: case 0x120: value = m_divu.DVSR; break;
    case 0x104: case 0x124: value = m_divu.DVDNT; break;
    case 0x108: case 0x128: value = m_divu.DVCR; break;
    case 0x10C: case 0x12C: value = INTC.VCRDIV; break;
    case 0x110: case 0x130: value = m_divu.DVDNTH; break;
    case 0x114: case 0x134: value = m_divu.DVDNTL; break;
    case 0x118: case 0x138: value = m_divu.DVDNTUH; break;
    case 0x11C: case 0x13C: value = m_divu.DVDNTUL; break;
    case 0x180: case 0x190: value = m_dma[(address >> 4) & 1].source; break;
    case 0x184: case 0x194: value = m_dma[(address >> 4) & 1].target; break;
    case 0x188: case 0x198: value = m_dma[(address >> 4) & 1].count; break;
    case 0x18C: case 0x19C: value = m_dma[(address >> 4) & 1].control; break;
    case 0x1A0: value = INTC.VCRDMA[0]; break;
    case 0x1A8: value = INTC.VCRDMA[1]; break;
    case 0x1B0: value = m_dmaOperation; break;
    case 0x1E0: value = m_master ? 0x03F0 : 0x83F0; break; // BCR1: which of the two CPUs this is
    default: break;
    }
    // (a word or byte of a long word register)
    if (size == 2) {
        return (address & 2) ? (value & 0xFFFF) : (value >> 16);
    }
    if (size == 1) {
        return (value >> ((3 - (address & 3)) * 8)) & 0xFF;
    }
    return value;
}

void SH2::WriteRegister(uint32 address, unsigned size, uint32 value) {
    if (address >= 0x80 && address < 0x84) { // the watchdog timer: words with a key (bytes are not taken)
        if (size == 2) {
            WriteWatchdog(address & ~1u, static_cast<uint16>(value));
        } else if (size == 4) {
            WriteWatchdog(0x80, static_cast<uint16>(value >> 16));
            WriteWatchdog(0x82, static_cast<uint16>(value));
        }
        return;
    }
    if (address < 0x100) {
        if (size > 1) {
            for (unsigned i = 0; i < size; i++) {
                WriteRegister(address + i, 1, (value >> ((size - 1 - i) * 8)) & 0xFF);
            }
            return;
        }
        const uint8 byte = static_cast<uint8>(value);
        auto high = [&](uint16 &reg) { reg = static_cast<uint16>((reg & 0x00FF) | (byte << 8)); };
        auto low = [&](uint16 &reg) { reg = static_cast<uint16>((reg & 0xFF00) | byte); };
        switch (address) {
        case 0x10: m_frt.TIER = (byte & 0x8E) | 0x01; RecalcInterrupts(); break;
        case 0x11: // (flags can only be cleared)
            SyncTimer();
            m_frt.FTCSR = static_cast<uint8>((m_frt.FTCSR & byte & 0x8E) | (byte & 0x01));
            RecalcInterrupts();
            break;
        case 0x12: m_frt.latch = byte; break;
        case 0x13: SyncTimer(); m_timerQuiet = 0; m_frt.FRC = static_cast<uint16>((m_frt.latch << 8) | byte); break;
        case 0x14: m_frt.latch = byte; break;
        case 0x15: SettleTimer(); ((m_frt.TOCR & 0x10) ? m_frt.OCRB : m_frt.OCRA) = static_cast<uint16>((m_frt.latch << 8) | byte); break;
        case 0x16: SyncTimer(); m_timerQuiet = 0; m_frt.TCR = byte & 0x83; break;
        case 0x17: m_frt.TOCR = (byte & 0x13) | 0xE0; break;
        case 0x60: high(INTC.IPRB); RecalcInterrupts(); break;
        case 0x61: break;
        case 0x62: high(INTC.VCRA); break;
        case 0x63: low(INTC.VCRA); break;
        case 0x64: high(INTC.VCRB); break;
        case 0x65: low(INTC.VCRB); break;
        case 0x66: high(INTC.VCRC); break;
        case 0x67: low(INTC.VCRC); break;
        case 0x68: high(INTC.VCRD); break;
        case 0x69: break;
        case 0x71: m_dma[0].request = byte & 3; break;
        case 0x72: m_dma[1].request = byte & 3; break;
        case 0x91: m_standby = byte & 0xDF; break;
        case 0x92:
            m_cacheControl = byte & 0xCF;
            if (byte & CacheTags::kPurge) {
                m_cache.PurgeAll();
                Forget();
            }
            break;
        case 0xE0: high(INTC.ICR); break;
        case 0xE1: low(INTC.ICR); break;
        case 0xE2: high(INTC.IPRA); RecalcInterrupts(); break;
        case 0xE3: low(INTC.IPRA); RecalcInterrupts(); break;
        case 0xE4: high(INTC.VCRWDT); break;
        case 0xE5: low(INTC.VCRWDT); break;
        default: break;
        }
        return;
    }
    if (address < 0x140) {
        DivideWait();
    }
    switch (address & 0x1FC) {
    case 0x100: case 0x120: m_divu.DVSR = value; break;
    case 0x104: case 0x124:
        m_divu.DVDNT = value;
        m_divu.ready = m_machine.Now() + m_cyclesExecuted + (Divide32() ? 41 : 9) + (PC >> 1 & 1);
        break;
    case 0x108: case 0x128:
        m_divu.DVCR = value & 3;
        RecalcInterrupts();
        break;
    case 0x10C: case 0x12C: INTC.VCRDIV = static_cast<uint16>(value); break;
    case 0x110: case 0x130: m_divu.DVDNTH = value; break;
    case 0x114: case 0x134:
        m_divu.DVDNTL = value;
        m_divu.ready = m_machine.Now() + m_cyclesExecuted + (Divide64() ? 41 : 9) + (PC >> 1 & 1);
        break;
    case 0x118: case 0x138: m_divu.DVDNTUH = value; break;
    case 0x11C: case 0x13C: m_divu.DVDNTUL = value; break;
    case 0x180: case 0x190: m_dma[(address >> 4) & 1].source = value; break;
    case 0x184: case 0x194: m_dma[(address >> 4) & 1].target = value; break;
    case 0x188: case 0x198: m_dma[(address >> 4) & 1].count = value & 0xFFFFFF; break;
    case 0x18C: case 0x19C: {
        DmaChannel &channel = m_dma[(address >> 4) & 1];
        // (the "transfer ended" flag can only be cleared)
        channel.control = (value & 0xFFFD) | (channel.control & value & 2);
        StartDma();
        RecalcInterrupts();
        break;
    }
    case 0x1A0: INTC.VCRDMA[0] = value & 0xFF; break;
    case 0x1A8: INTC.VCRDMA[1] = value & 0xFF; break;
    case 0x1B0:
        m_dmaOperation = (value & 0x9) | (m_dmaOperation & value & 0x6);
        StartDma();
        RecalcInterrupts();
        break;
    default: break;
    }
}

// The divider: 32 / 32 bits and 64 / 32 bits, signed, with the results the hardware gives on overflow
void SH2::DivideWait() {
    const uint64 now = m_machine.Now() + m_cyclesExecuted;
    if (m_divu.ready > now) {
        m_cyclesExecuted += m_divu.ready - now;
    }
}

bool SH2::Divide32() {
    const sint32 dividend = static_cast<sint32>(m_divu.DVDNT);
    const sint32 divisor = static_cast<sint32>(m_divu.DVSR);
    if (divisor != 0) {
        if (dividend == INT32_MIN && divisor == -1) {
            m_divu.DVDNTL = m_divu.DVDNT = 0x80000000u;
            m_divu.DVDNTH = 0;
        } else {
            m_divu.DVDNTL = m_divu.DVDNT = static_cast<uint32>(dividend / divisor);
            m_divu.DVDNTH = static_cast<uint32>(dividend % divisor);
        }
    } else {
        m_divu.DVDNTH = static_cast<uint32>(dividend >> 29);
        if (m_divu.DVCR & 2) {
            m_divu.DVDNTL = m_divu.DVDNT = (static_cast<uint32>(dividend) << 3) | ((~static_cast<uint32>(dividend) >> 31) & 7);
        } else {
            m_divu.DVDNTL = m_divu.DVDNT = dividend < 0 ? 0x80000000u : 0x7FFFFFFFu;
        }
        m_divu.DVCR |= 1;
        RecalcInterrupts();
    }
    m_divu.DVDNTUH = m_divu.DVDNTH;
    m_divu.DVDNTUL = m_divu.DVDNTL;
    return divisor != 0;
}

bool SH2::Divide64() {
    sint64 dividend = static_cast<sint64>((static_cast<uint64>(m_divu.DVDNTH) << 32) | m_divu.DVDNTL);
    const sint32 divisor = static_cast<sint32>(m_divu.DVSR);
    bool overflow = false;
    if (divisor == 0) {
        overflow = true;
    } else if (dividend == -0x80000000ll && (divisor == 1 || divisor == -1)) {
        m_divu.DVDNTH = m_divu.DVDNTUH = 0;
        m_divu.DVDNT = m_divu.DVDNTL = m_divu.DVDNTUL = 0x80000000u;
        return true;
    } else if (dividend == INT64_MIN && divisor == -1) {
        overflow = true;
    } else {
        const sint64 quotient = dividend / divisor;
        const sint32 remainder = static_cast<sint32>(dividend % divisor);
        if (((quotient == INT32_MIN && divisor > 0) || (quotient == 0x80000000ll && divisor < 0)) && remainder == 0) {
            m_divu.DVDNTL = m_divu.DVDNT = static_cast<uint32>(quotient);
            m_divu.DVDNTH = static_cast<uint32>(remainder);
        } else if (quotient <= INT32_MIN || quotient > INT32_MAX) {
            overflow = true;
        } else {
            m_divu.DVDNTL = m_divu.DVDNT = static_cast<uint32>(quotient);
            m_divu.DVDNTH = static_cast<uint32>(remainder);
        }
    }
    if (overflow) {
        // (the hardware notices after three steps of its division, and leaves what those made)
        const sint64 original = dividend;
        bool q = dividend < 0;
        const bool m = divisor < 0;
        for (int i = 0; i < 3; i++) {
            if (q == m) {
                dividend = static_cast<sint64>(static_cast<uint64>(dividend) - (static_cast<uint64>(static_cast<sint64>(divisor)) << 32));
            } else {
                dividend = static_cast<sint64>(static_cast<uint64>(dividend) + (static_cast<uint64>(static_cast<sint64>(divisor)) << 32));
            }
            q = dividend < 0;
            dividend = static_cast<sint64>((static_cast<uint64>(dividend) << 1) | (q == m));
        }
        if (m_divu.DVCR & 2) {
            m_divu.DVDNTL = m_divu.DVDNT = static_cast<uint32>(dividend);
        } else {
            m_divu.DVDNTL = m_divu.DVDNT = static_cast<sint32>((original >> 32) ^ divisor) < 0 ? 0x80000000u : 0x7FFFFFFFu;
        }
        m_divu.DVDNTH = static_cast<uint32>(dividend >> 32);
        m_divu.DVCR |= 1;
        RecalcInterrupts();
    }
    m_divu.DVDNTUH = m_divu.DVDNTH;
    m_divu.DVDNTUL = m_divu.DVDNTL;
    return !overflow;
}

// The DMA controller. It shares the bus with the CPU: a unit is a read and its write, which nothing comes between, and
// after each the CPU has its turn if it wants one (measured on the core; docs/ST-V-TIMING.md).
bool SH2::DmaWants(unsigned index) const {
    return (m_dma[index].control & 3) == 1 && (m_dmaOperation & 7) == 1;
}

void SH2::StartDma() {
    const bool running = DmaWants(0) || DmaWants(1);
    if (running && !m_dmaRunning) {
        m_dmaReady = m_machine.Now() + m_cyclesExecuted + 3;
        m_dmaHadBus = false;
    }
    m_dmaRunning = running;
    if (running && flat) {
        const uint64 free = m_busFree;
        DmaUntil(UINT64_MAX, false); // (all of it, now)
        m_busFree = free;
        return;
    }
    if (running) {
        Attend();
    }
}

// The units that begin up to this time; `access`: the CPU is about to use the bus, which has had its turn before if
// both were waiting
void SH2::DmaUntil(uint64 now, bool access) {
    while (m_dmaRunning) {
        const uint64 start = std::max(m_dmaReady, m_busFree);
        if (start > now && !(access && !m_dmaHadBus && m_dmaReady <= m_busFree)) {
            break;
        }
        unsigned index = DmaWants(0) ? 0 : 1;
        if ((m_dmaOperation & 8) && DmaWants(0) && DmaWants(1)) {
            index = m_dmaNext; // (in turns)
        }
        if (m_dma[index].over) {
            m_dma[index].over = false;
            m_dma[index].control |= 2;
            m_dmaRunning = DmaWants(0) || DmaWants(1);
            RecalcInterrupts();
            continue;
        }
        DmaUnit(m_dma[index], start);
        m_dmaNext = index ^ 1;
    }
    if (access) {
        m_dmaHadBus = false;
    }
}

void SH2::DmaUnit(DmaChannel &channel, uint64 start) {
    static constexpr uint32 kUnit[4] = {1, 2, 4, 4};
    const uint32 unit = kUnit[(channel.control >> 10) & 3];
    const bool line = ((channel.control >> 10) & 3) == 3; // (16 bytes: four long words, read together)
    const uint32 sourceMode = line ? 1 : (channel.control >> 12) & 3, targetMode = (channel.control >> 14) & 3;
    const AreaCost &from = CostOf(m_machine, channel.source), &to = CostOf(m_machine, channel.target);
    const uint32 words = line ? 4 : 1;
    // The time: the read ...
    if (!flat) {
        const uint32 read = (line ? from.line : unit == 4 ? from.read32 : from.read16) - ((from.use & kScuSide) != 0);
        const uint32 write = (unit == 4 ? to.write32 : to.write16) + ((to.use & kScuSide) != 0);
        const uint64 at = BusAccess(start, from.use, read + words * write);
        // ... and the writes behind it
        uint64 end = at + read + ((from.use | to.use) & kScuSide ? 1 : 0);
        for (uint32 i = 0; i < words; i++) {
            end = m_machine.BusFrom(end, to.use & kScuSide, true, true);
            if (to.use & kScuSide) {
                m_machine.ScuWriting(end, channel.target, unit == 4 ? to.behind32 : to.behind16, &to == &kVdp2 || &to == &kColors, &to == &kVdp2);
            }
            end += write;
        }
        m_busFree = std::max(end, m_busFree);
        m_machine.BusKept(*this, m_busFree);
        m_dmaReady = m_busFree;
    }
    m_dmaHadBus = true;
    m_turn = 0;
    // The data
    const uint32 value = channel.control >> 10 & 3;
    auto step = [unit](uint32 &address, uint32 mode) {
        address += mode == 1 ? unit : mode == 2 ? 0 - unit : 0;
    };
    uint32 data[4] = {};
    m_untimed = true;
    for (uint32 i = 0; i < words; i++) {
        const uint32 a = (channel.source & 0x07FFFFFFu) | 0x20000000u;
        data[i] = value == 0 ? Read8(a) : value == 1 ? Read16(a) : Read32(a);
        step(channel.source, sourceMode);
    }
    for (uint32 i = 0; i < words && !channel.over; i++) {
        const uint32 a = (channel.target & 0x07FFFFFFu) | 0x20000000u;
        if (value == 0) {
            Write8(a, static_cast<uint8>(data[i]));
        } else if (value == 1) {
            Write16(a, static_cast<uint16>(data[i]));
        } else {
            Write32(a, data[i]);
        }
        step(channel.target, targetMode);
        channel.count = (channel.count - 1) & 0xFFFFFF;
        channel.over = channel.count == 0;
    }
    m_untimed = false;
}

// ---------------------------------------------------------------------------------------------------------
// Interrupts

void SH2::SetExternalInterrupt(uint8 level, uint8 vector) {
    ComeBack();
    INTC.externalLevel = level;
    INTC.externalVector = vector;
    RecalcInterrupts();
}

void SH2::SetNMI() {
    ComeBack();
    INTC.nmi = true;
    RecalcInterrupts();
}

void SH2::RecalcInterrupts() {
    uint8 level = 0, vector = 0, source = kSourceNone;
    auto consider = [&](bool active, uint32 itsLevel, uint32 itsVector, uint8 itsSource) {
        if (active && itsLevel > level) {
            level = static_cast<uint8>(itsLevel);
            vector = static_cast<uint8>(itsVector);
            source = itsSource;
        }
    };
    consider(INTC.nmi, 16, 11, kSourceNMI);
    consider(INTC.externalLevel != 0, INTC.externalLevel, INTC.externalVector, kSourceExternal);
    consider((m_divu.DVCR & 3) == 3, INTC.IPRA >> 12, INTC.VCRDIV & 0x7F, kSourceDivider);
    consider((m_dma[0].control & 6) == 6, (INTC.IPRA >> 8) & 15, INTC.VCRDMA[0] & 0x7F, kSourceDma0);
    consider((m_dma[1].control & 6) == 6, (INTC.IPRA >> 8) & 15, INTC.VCRDMA[1] & 0x7F, kSourceDma1);
    const uint32 timerLevel = (INTC.IPRB >> 8) & 15;
    const uint8 timerFlags = m_frt.FTCSR & m_frt.TIER;
    consider(timerFlags & 0x80, timerLevel, (INTC.VCRC >> 8) & 0x7F, kSourceCapture);
    consider(timerFlags & 0x0C, timerLevel, INTC.VCRC & 0x7F, kSourceCompare);
    consider(timerFlags & 0x02, timerLevel, (INTC.VCRD >> 8) & 0x7F, kSourceOverflow);
    consider((m_wdt.WTCSR & 0xC0) == 0x80, (INTC.IPRA >> 4) & 15, (INTC.VCRWDT >> 8) & 0x7F, kSourceWatchdog);
    INTC.pending.level = level;
    INTC.pending.vector = vector;
    INTC.pending.source = source;
    const bool pending = level > SR.ILevel;
    if (pending && !m_intrFlags.pending) {
        }
    m_intrFlags.pending = pending;
    if (pending) {
        Attend();
    }
}

void SH2::EnterException(uint8 vector, uint32 returnAddress) {
    R[15] -= 4;
    Write32(R[15], SR.u32);
    R[15] -= 4;
    Write32(R[15], returnAddress);
    PC = Read32(VBR + static_cast<uint32>(vector) * 4);
}

void SH2::TakeInterrupt() {
    const uint8 level = INTC.pending.level, vector = INTC.pending.vector, source = INTC.pending.source;
    EnterException(vector, PC);
    SR.ILevel = level > 15 ? 15 : level;
    if (source == kSourceNMI) {
        INTC.nmi = false;
    } else if (source == kSourceExternal) {
        m_machine.AcknowledgeExternalInterrupt(*this); // (the line's source takes it back, or raises the next)
    }
    RecalcInterrupts();
}

// ---------------------------------------------------------------------------------------------------------
// Running

uint64 SH2::Advance(uint64 cycles, uint64 spillover, uint64 inside) {
    m_cyclesExecuted = spillover;
    m_timerSynced = spillover;
    m_ahead = false; // (how far it had gone ahead is where it is now)
    m_spin.pc = 0;
    m_shared = m_until = cycles;
    m_private = inside;
    while (m_cyclesExecuted < m_until || GoAhead()) {
        if (m_dmaRunning) [[unlikely]] {
            DmaUntil(m_machine.Now() + m_cyclesExecuted, false);
        }
        if (m_yieldRequest) [[unlikely]] {
            m_yieldRequest = false;
            RecalcInterrupts(); // (the flag that made the code stop is the interrupts' again)
            break;
        }
        if (m_sleep) {
            // (asleep until an interrupt)
            if (m_standbyLeft) {
                const uint64 left = cycles - m_cyclesExecuted;
                if (!INTC.nmi || m_standbyLeft > left) {
                    m_standbyLeft -= INTC.nmi ? left : 0;
                    m_cyclesExecuted = cycles;
                    Marked();
                    break;
                }
                m_cyclesExecuted += m_standbyLeft;
                m_standbyLeft = 0;
                m_timerSynced = m_cyclesExecuted; // (the timers stood still)
            }
            if (!m_intrFlags.pending) {
                if (m_dmaRunning) {
                    m_cyclesExecuted = std::min(cycles, m_cyclesExecuted + 8);
                    Marked();
                    continue;
                }
                m_cyclesExecuted = cycles;
                Marked();
                break;
            }
            m_sleep = false;
            PC += 2;
        }
        m_until = m_ahead ? m_private : m_shared; // (Attend)
        if (RunNative()) {
            continue;
        }
        if (m_ahead) {
            break; // (the next instruction waits for its turn)
        }
        m_cyclesExecuted += Interpret();
        Marked();
        m_until = m_shared;
    }
    EndTurn();
    return m_cyclesExecuted;
}

void SH2::EndTurn() {
    const uint64 passed = m_cyclesExecuted > m_timerSynced ? m_cyclesExecuted - m_timerSynced : 0;
    if (m_timerOwed + passed < m_timerQuiet) [[likely]] {
        m_timerOwed += passed;
        m_timerSynced = m_cyclesExecuted;
    } else {
        SyncTimer();
    }
}

// Before an instruction, when what the other CPU sees has to wait: whether this one may go on with what stays inside it
bool SH2::MayGoAhead() const {
    return !m_ahead && !m_intrFlags.pending && !m_dmaRunning && !m_yieldRequest && !m_machine.Cut() && Steady() && m_machine.Other(*this).Steady();
}

void SH2::CopyAhead() {
    EndTurn(); // (no interrupt comes of it: Steady)
    m_copy = {R, PC, PR, GBR, VBR, SR.u32, m_delaySlotTarget, m_fetched, mark, MAC.u64, m_cyclesExecuted, m_productReady, m_timerSynced, m_timerOwed, m_timerQuiet,
              m_frt, m_wdt, m_divu, m_cache.LastUsed(), shares, m_loaded, m_delaySlot, m_intrFlags.allow};
    m_ahead = true;
    m_until = m_private;
    m_spin.pc = 0; // (what it reads from here on is noted: KeptRead)
}

uint64 SH2::PutBack() {
    const Copy &c = m_copy;
    R = c.r, PC = c.pc, PR = c.pr, GBR = c.gbr, VBR = c.vbr, SR.u32 = c.sr, m_delaySlotTarget = c.delaySlotTarget, m_fetched = c.fetched, mark = c.mark;
    MAC.u64 = c.mac, m_cyclesExecuted = c.cycles, m_productReady = c.productReady, m_timerSynced = c.timerSynced, m_timerOwed = c.timerOwed, m_timerQuiet = c.timerQuiet;
    m_frt = c.frt, m_wdt = c.wdt, m_divu = c.divu, m_cache.PutBack(c.used), m_latest = {}, shares = c.shares, m_loaded = c.loaded, m_delaySlot = c.delaySlot, m_intrFlags.allow = c.allow;
    m_ahead = false;
    m_spin.pc = 0;
    RecalcInterrupts();
    return m_cyclesExecuted;
}

// Translated code goes back to the start of a loop that only looks at something (translate.py: WAITS). When that found the CPU as the time
// before, and it has had nothing to do with the bus or with a register that changes, then it goes round just like that until its turn is
// over, for nobody else does anything before: those times are done at once, to the clock, and to where each instruction began
void SH2::Again(uint32 pc) {
    Spin &s = m_spin;
    if (s.pc == pc && s.r == R && s.sr == SR.u32 && s.busFree == m_busFree && s.touched == m_touched && s.fetched == m_fetched && s.loaded == m_loaded && s.pr == PR && s.gbr == GBR &&
        s.vbr == VBR && s.mac == MAC.u64 && s.productReady == m_productReady && s.productReady <= m_machine.Now() + s.cycles && s.interpreted == shares.interpreted) {
        const uint64 each = m_cyclesExecuted - s.cycles;
        const uint32 steps = mark - s.mark;
        if (each && steps < marks.size() && m_cyclesExecuted + each < m_until) {
            uint64 times = (m_until - 1 - m_cyclesExecuted) / each;
            if (m_flagsRead) { // (only until the timer itself sets one)
                const uint64 counted = m_timerOwed + m_cyclesExecuted - m_timerSynced;
                times = std::min(times, counted < m_timerQuiet ? (m_timerQuiet - counted - 1) / each : 0);
            }
            const uint32 last = mark + static_cast<uint32>(times) * steps;
            for (uint32 i = mark + 1; i != last + 1; i++) {
                marks[i % 4096] = marks[(i - steps) % 4096] + static_cast<uint32>(each);
            }
            mark = last;
            m_cyclesExecuted += times * each;
            shares.native += times * steps;
        }
    }
    s = {pc, PR, GBR, VBR, SR.u32, m_fetched, mark, m_loaded, R, MAC.u64, m_cyclesExecuted, m_productReady, m_busFree, m_touched, shares.interpreted};
    m_flagsRead = false;
}

void SH2::RequestYield() {
    m_machine.Other(*this).ComeBack();
    ComeBack();
    if (m_machine.Runs(*this)) {
        Now().yielded = true;
    }
    m_yieldRequest = true;
    m_intrFlags.pending = true;
    Attend();
}

// From here on something else than the other CPU can stop this one (Steady): its turn ends, and the machine sees that
void SH2::EndSteady() {
    m_machine.Other(*this).ComeBack();
    if (m_machine.slaveEnabled) {
        Shorten(0);
    }
}

void SH2::ComeBack() {
    if (m_ahead) [[unlikely]] {
        m_machine.PutBack(*this);
    }
}

// This CPU writes there: whether the other, ahead, ought to have seen it
void SH2::Reach(uint32 a) {
    SH2 &other = m_machine.Other(*this);
    if (a >= 0xFFFFFE00u && (a & 0x1FF) <= 0x10) { // (the timer's interrupts switched on, perhaps: Steady)
        EndSteady();
    }
    if (!other.m_ahead) {
        return;
    }
    if (a >> 29 > 1) {
        return;
    }
    a &= 0x07FFFFFCu;
    if (a >= 0x06000000u || a >> 20 == 2) {
        const uint32 at = (a & 0xFFFFCu) | (a >= 0x06000000u ? 0 : 0x100000u);
        if (other.HasRead(at) || m_machine.code.Watched(at)) {
            m_machine.PutBack(other);
        }
    } else if (a < 0x05A00000u || a >= 0x05FE0000u || a >> 20 == 0x5D) {
        m_machine.PutBack(other); // (interrupts, DMA, what is due next)
    }
}

// A read that stays inside: its cache holds the line, and nothing but a write (Reach) changes what is there
bool SH2::KeptRead(uint32 a) {
    if (a >> 29 == 6 || a == 0xFFFFFE11u || a >> 6 == 0xFFFFFF00u >> 6) {
        return true; // (the cache as memory; the timer's flags, which a slave waits at: TriggerInputCapture; the divider)
    }
    if (a >> 29 || !(m_cacheControl & CacheTags::kEnable) || !CacheHolds(a)) {
        return false;
    }
    a &= 0x07FFFFFCu;
    if (a >= 0x06000000u || a >> 20 == 2) {
        const uint32 at = (a & 0xFFFFCu) | (a >= 0x06000000u ? 0 : 0x100000u);
        if (HasRead(at)) {
            return true;
        }
        if (m_readCount == m_read.size()) {
            return false;
        }
        m_read[m_readCount++] = at;
        return true;
    }
    return a < 0x00080000u || (a >= 0x02000000u && a < 0x04FFFFF0u);
}

bool SH2::Waits(uint32 pc, uint16 opcode, uint32 pcBase) {
    return Waits<-1, true>(g_opKinds[opcode], pc, opcode, pcBase);
}

// An instruction, without the time it takes to fetch
uint16 SH2::Peek16(uint32 pc) const {
    return (pc & 0xC6000000u) == 0x06000000u ? Get16(&m_machine.ramHigh[pc & 0xFFFFEu]) : m_machine.BusRead16(pc & 0x07FFFFFEu);
}

// One instruction, or an interrupt taken; the cycles it takes besides those of its accesses, which are counted as they are made
uint64 SH2::Interpret() {
    if (m_intrFlags.pending && m_intrFlags.allow && !m_delaySlot) {
        TakeInterrupt();
        return 9;
    }
    TimeFetch(PC);
    const uint16 opcode = Peek16(PC);
#ifdef SH2_EXPLORE
    if (explore) {
        explore(*this, opcode);
    }
#endif
    shares.interpreted++;
    m_intrFlags.allow = true;
    const OpTiming &timing = g_opTiming[opcode];
    uint32 cycles = timing.cycles;
    // A register loaded by the instruction just before is there one cycle late; a memory access (or one of the
    // multiplier) of an instruction in the second half of a long word is in the way of the next fetch, and what it
    // loads is then there in time. Not so if there is no fetch then: a jump is next, or the instruction is in a delay
    // slot and the jump leads to the second half of a long word
    cycles += (timing.reads & m_loaded) != 0;
    cycles += timing.memory && (PC & 2) && !(m_delaySlot ? m_delaySlotTarget & 2 : g_opTiming[Peek16(PC + 2)].jump);
    if (timing.usesProduct) {
        const uint64 now = m_machine.Now() + m_cyclesExecuted;
        if (m_productReady > now) {
            m_cyclesExecuted += m_productReady - now;
        }
    }
    const uint32 pc = PC;
    Execute(opcode);
    if (timing.product) {
        m_productReady = m_machine.Now() + m_cyclesExecuted + cycles + timing.product;
    }
    if (timing.taken && (m_delaySlot || PC != pc + 2)) {
        cycles += timing.taken;
    }
    m_loaded = timing.loads && !(pc & 2) ? LoadTarget(opcode) : 0;
    return cycles;
}

void SH2::WriteSR(uint32 value) {
    SR.u32 = value & 0x3F3u;
    m_intrFlags.pending = INTC.pending.level > SR.ILevel;
    if (m_intrFlags.pending) {
        Attend();
    }
}

void SH2::Execute(uint16 opcode) {
    const uint32 pc = PC;
    const bool inSlot = m_delaySlot;
    const uint32 slotTarget = m_delaySlotTarget;
    m_delaySlot = false;
    uint32 next = pc + 2;
    bool jumped = false;
    const uint32 d8 = opcode & 0xFF;
    const sint32 imm = static_cast<sint8>(opcode);
    const uint32 Rn = R[(opcode >> 8) & 15];
    auto delayed = [&](uint32 target) { SetupDelaySlot(target); };

    const Op op = g_opKinds[opcode];
    switch (op) {
    case Op::SLEEP:
        EndSteady();
        m_sleep = true;
        if (m_standby & 0x80) { // standby: the watchdog timer then counts to its end once while the clock settles
            static constexpr unsigned kShift[8] = {1, 6, 7, 8, 9, 10, 12, 13};
            m_standbyLeft = 256ull << kShift[m_wdt.WTCSR & 7];
            SettleTimer();
            m_frt = {};
        }
        next = pc; // (stays here until an interrupt wakes it)
        break;
    case Op::BF:
        if (!SR.T) { next = pc + 4 + static_cast<uint32>(imm * 2); }
        break;
    case Op::BT:
        if (SR.T) { next = pc + 4 + static_cast<uint32>(imm * 2); }
        break;
    case Op::BFS:
        if (!SR.T) { delayed(pc + 4 + static_cast<uint32>(imm * 2)); }
        break;
    case Op::BTS:
        if (SR.T) { delayed(pc + 4 + static_cast<uint32>(imm * 2)); }
        break;
    case Op::BRA: delayed(pc + 4 + static_cast<uint32>((static_cast<sint32>(opcode << 20) >> 20) * 2)); break;
    case Op::BRAF: delayed(pc + 4 + Rn); break;
    case Op::BSR: {
        const uint32 target = pc + 4 + static_cast<uint32>((static_cast<sint32>(opcode << 20) >> 20) * 2);
        PR = pc + 4;
        delayed(target);
        break;
    }
    case Op::BSRF: PR = pc + 4; delayed(pc + 4 + Rn); break;
    case Op::JMP: delayed(Rn); break;
    case Op::JSR: { const uint32 target = Rn; PR = pc + 4; delayed(target); break; }
    case Op::TRAPA:
        EnterException(static_cast<uint8>(d8), pc + 2);
        jumped = true;
        break;
    case Op::RTE: {
        const uint32 target = Read32(R[15]);
        R[15] += 4;
        const uint32 sr = Read32(R[15]);
        R[15] += 4;
        WriteSR(sr);
        delayed(target);
        break;
    }
    case Op::RTS: delayed(PR); break;
    case Op::Illegal: {
        static unsigned reports = 8;
        if (reports) {
            reports--;
            fprintf(stderr, "%s CPU: illegal instruction %04X at %08X\n", m_master ? "master" : "slave", opcode, pc);
        }
        EnterException(inSlot ? 6 : 4, pc);
        jumped = true;
        break;
    }
    default: Do<-1>(op, opcode, inSlot ? slotTarget + 2 : pc + 4); break;
    }
    if (!jumped) {
        PC = inSlot ? slotTarget : next;
    }
}

} // namespace mare::stv::machine
