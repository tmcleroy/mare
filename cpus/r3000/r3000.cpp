// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#include "r3000.h"

#include <algorithm>
#include <bit>

namespace mare {
#ifdef R3000_WATCH // (tools/probe: told of what the program touches and runs)
void (*r3000Watch)(char kind, uint32_t address, uint32_t value, int size, const R3000 &cpu) = nullptr;
bool r3000WatchReads = false;
#define WATCH(kind, address, value, size) \
    if (r3000Watch) { \
        r3000Watch(kind, address, value, size, *this); \
    }
#else
#define WATCH(kind, address, value, size)
#endif
namespace {
constexpr uint32_t kIsolate = 1u << 16, kBootVectors = 1u << 22;
constexpr uint32_t kCacheOn = 1u << 11;

inline int32_t S(uint32_t v) {
    return static_cast<int32_t>(v);
}
inline uint32_t Physical(uint32_t address) {
    return address < 0xC0000000 ? address & 0x1FFFFFFF : address;
}
} // namespace

void R3000::Reset() {
    memset(r, 0, sizeof r);
    memset(m_line, 0, sizeof m_line);
    hi = lo = cause = epc = badAddress = cacheControl = 0;
    status = kBootVectors;
    pc = 0xBFC00000;
    next = pc + 4;
    m_load = m_nextLoad = {};
    m_inDelay = m_branch = m_busError = false;
    m_mulDone = m_gteDone = clock;
    m_busFree = m_outsideFree = m_outsideEnd = m_loadReady = clock;
    std::fill(m_stores, m_stores + 4, clock);
    m_page = kNoPage;
    m_loadChained = false;
    m_loadReg = m_loadAge = 0;
    m_gteReg = -1;
    m_taken = {};
    m_busRam = false;
    SetRefresh(256);
}

void R3000::Raise(Exception code, int coprocessor) {
    // The mode bits move up two places: interrupts off, kernel mode
    status = (status & ~0x3Fu) | (status << 2 & 0x3F);
    cause = (cause & 0x0000FF00) | static_cast<uint32_t>(code) << 2 | static_cast<uint32_t>(coprocessor) << 28;
    epc = m_current;
    if (m_inDelay) {
        epc -= 4;
        cause |= 0x80000000;
    }
    pc = status & kBootVectors ? 0xBFC00180 : 0x80000080;
    next = pc + 4;
    m_branch = false;
    m_nextLoad = {};
    m_raised = true;
}

uint32_t R3000::FetchWord() {
    FetchTime();
    const uint32_t address = Physical(pc);
    if (address < ramWindow) {
        uint32_t value;
        memcpy(&value, ram + (address & ramMask), 4);
        return value;
    }
    return m_bus.Fetch(address);
}

// What the instruction at the program counter takes to come
void R3000::FetchTime() {
    const uint32_t address = Physical(pc);
    const bool inRam = address < ramWindow;
    const bool cached = pc < 0xA0000000 && (cacheControl & kCacheOn);
    if (cached) {
        uint32_t &line = m_line[(pc >> 4) & 0xFF];
        const uint32_t tag = address & ~0xFu, word = (pc >> 2) & 3;
        if ((line & ~0xFu) != tag || !(line >> word & 1)) {
            // From RAM the line is filled from this word to its end, from ROM only this word
            const uint32_t valid = inRam ? 0xFu << word & 0xF : 1u << word;
            line = tag | ((line & ~0xFu) == tag ? line & 0xF : 0) | valid;
            if (inRam) { // the word asked for is there after five clocks; the bus is taken for the whole line's eight
                clock = RamAt(std::max(clock, m_busFree));
                m_busFree = clock + 8;
                clock += 5;
                m_page = kNoPage;
            } else {
                WaitRom(address);
            }
        }
    } else if (inRam) {
        // (behind a store the RAM's page has to change)
        clock = RamAt(std::max(clock, m_busFree + (m_page != kNoPage && m_busFree > clock ? 3 : 0))) + 5;
        m_busFree = clock;
        m_page = kNoPage;
    } else {
        WaitRom(address);
    }
}

// A word of program from ROM takes what a load of one does
void R3000::WaitRom(uint32_t address) {
    R3000Bus::External time;
    m_bus.Outside(address, 4, false, time);
    const int64_t start = BusAt(std::max({clock, m_busFree, m_outsideFree}));
    m_busRam = false;
    m_outsideFree = start + time.access + time.recovery;
    clock = start + time.access + 2;
    m_busFree = clock;
    m_page = kNoPage;
}

// Times here are of when an instruction starts, which `clock` has passed by one as it runs. `latency`: from the bus taking
// the load to when an instruction may use the register. Returns when the bus took it.
int64_t R3000::LoadTime(int64_t latency, int reg, int64_t from, bool isRam) {
    const int64_t now = clock - 1;
    m_loadChained = m_busFree > now && m_loadReg && m_loadReg != reg;
    const int64_t ask = std::max({now, m_busFree + (m_loadReg && m_loadReg == reg ? 1 : 0), from});
    const int64_t at = isRam ? RamAt(ask) : BusAt(ask);
    m_busRam = isRam;
    m_busFree = at + latency - 3;
    m_loadReady = at + latency;
    m_loadAge = 0;
    m_page = kNoPage;
    clock = reg ? at + 3 : at + latency - 2;
    return at;
}

void R3000::StoreTime(uint32_t at, int size) {
    const int64_t now = clock - 1;
    // It waits its turn while the program runs on, unless three are waiting already
    if (m_loadReg && m_busFree > now) {
        clock = m_busFree + 1; // (behind a load it can't)
    }
    const int64_t ask = std::max(clock - 1, m_busFree);
    const int64_t start = at < ramWindow ? RamAt(ask) : BusAt(ask);
    m_busRam = at < ramWindow;
    int64_t end;
    R3000Bus::External time;
    if (at < ramWindow) {
        const uint32_t page = at >> 10;
        end = start + (m_page == page ? 2 : m_page == kNoPage ? 3 : 6);
        m_page = page;
    } else if (m_bus.Outside(at, size, true, time)) {
        end = std::max(start + 2, m_outsideEnd + 1);
        m_outsideEnd = std::max(start + time.access + 2, m_outsideEnd + time.access + time.recovery);
        m_outsideFree = m_outsideEnd + time.turn;
        m_page = kNoPage;
    } else {
        end = start + 2;
        m_page = kNoPage;
    }
    m_busFree = end;
    if (m_stores[1] >= clock) {
        clock = m_stores[1] + 2;
    }
    m_stores[0] = m_stores[1];
    m_stores[1] = m_stores[2];
    m_stores[2] = m_stores[3];
    m_stores[3] = end;
}

// An instruction that uses the register of a load on its way waits for it; the one right behind the load gets the old value
inline void R3000::WaitLoad(uint32_t op) {
    const int rs = op >> 21 & 31, rt = op >> 16 & 31;
    const uint32_t group = op >> 26;
    if (m_loadAge++ == 0) {
        if (group == 0x12 && (rs & 0x1C) == 4 && rt == m_loadReg) { // (but for a write to the GTE, which waits, and gets the old one)
            clock = std::max(clock, m_loadReady - 2);
        }
        return;
    }
    bool uses = false;
    if (group == 0x10 || group == 0x12) { // (mtc, ctc)
        uses = (rs & 0x1C) == 4 && rt == m_loadReg;
    } else if (group != 2 && group != 3 && group != 0x0F) {
        const bool readsRt = group == 0 || group == 4 || group == 5 || group == 0x22 || group == 0x26 || (group >= 0x28 && group <= 0x2E);
        uses = rs == m_loadReg || (readsRt && rt == m_loadReg);
    }
    const int64_t ready = m_loadReady - (m_loadAge == 2 && !m_loadChained ? 1 : 0);
    if (clock >= m_loadReady) {
        m_loadReg = 0;
    } else if (uses) {
        clock = std::max(clock, ready);
        m_loadReg = 0;
    }
}

template <int kSize>
bool R3000::Load(uint32_t address, uint32_t &value, int reg) {
    if (address & (kSize - 1)) {
        badAddress = address;
        Raise(kLoadAddress);
        return false;
    }
    if (status & kIsolate) {
        value = 0;
        return true;
    }
    const uint32_t at = Physical(address);
    value = 0;
    if (at < ramWindow) {
        memcpy(&value, ram + (at & ramMask), kSize);
#ifdef R3000_WATCH
        if (r3000WatchReads) {
            WATCH('r', at, value, kSize);
        }
#endif
        LoadTime(9 + PageTurn(at), reg, 0, true);
        return true;
    }
    if (at - 0x1F800000 < 0x400) {
        memcpy(&value, scratch + (at & 0x3FF), kSize);
#ifdef R3000_WATCH
        if (r3000WatchReads) {
            WATCH('r', at, value, kSize);
        }
#endif
        return true;
    }
    if (at == 0xFFFE0130) {
        value = cacheControl;
        return true;
    }
    R3000Bus::External time;
    int64_t start;
    if (m_bus.Outside(at, kSize, false, time)) {
        start = LoadTime(time.access + 6, reg, m_outsideFree);
        m_outsideFree = start + time.access + time.recovery;
        m_outsideEnd = start + time.access;
    } else {
        start = LoadTime(7, reg);
    }
    // The part is read when the bus gets to it (the board's time is ours: what it adds, a DMA's, stays)
    const int64_t mine = clock;
    clock = start;
    value = m_bus.Read(at, kSize) & 0xFFFFFFFFu >> (32 - kSize * 8);
    clock += mine - start;
    if (m_busError) {
        m_busError = false;
        Raise(kBusData);
        return false;
    }
    return true;
}

template <int kSize>
void R3000::Store(uint32_t address, uint32_t value) {
    if (address & (kSize - 1)) {
        badAddress = address;
        Raise(kStoreAddress);
        return;
    }
    if (status & kIsolate) { // (how the cache is emptied)
        m_line[(address >> 4) & 0xFF] = 0;
        CodeChanged();
        return;
    }
    const uint32_t at = Physical(address);
    WATCH('w', at, value, kSize);
    if (at < ramWindow) {
        memcpy(ram + (at & ramMask), &value, kSize);
        Stored(at);
        StoreTime(at, kSize);
    } else if (at - 0x1F800000 < 0x400) {
        memcpy(scratch + (at & 0x3FF), &value, kSize);
    } else if (at == 0xFFFE0130) {
        cacheControl = value;
    } else {
        StoreTime(at, kSize);
        const int64_t mine = clock, there = std::max(m_busFree, clock);
        clock = there;
        m_bus.Write(at, value, kSize);
        clock += mine - there;
        if (m_busError) {
            m_busError = false;
            Raise(kBusData);
        }
    }
}

void R3000::Step() {
    m_current = pc;
    m_inDelay = m_branch;
    m_branch = false;
    if (pc & 3) {
        badAddress = pc;
        Raise(kLoadAddress);
        return;
    }
    const uint32_t op = FetchWord();
    if (m_busError) {
        m_busError = false;
        Raise(kBusFetch);
        return;
    }
    // An interrupt waits for a GTE command: the chip would run it and again on return (the BIOS steps over it)
    if ((cause & status & 0xFF00) && (status & 1) && (op & 0xFE000000) != 0x4A000000) {
        if (m_load.reg) {
            r[m_load.reg] = m_load.value;
        }
        m_load = {};
        Raise(kInterrupt);
        return;
    }
    if (m_loadReg) {
        WaitLoad(op);
    }
    WATCH('x', m_current & 0x1FFFFFFF, op, 4);
    clock++;
    pc = next;
    next += 4;

    const int rs = op >> 21 & 31, rt = op >> 16 & 31;
    const uint32_t imm = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(op)));
    const uint32_t uimm = op & 0xFFFF;
    const uint32_t address = r[rs] + imm;
    uint32_t v;
    switch (op >> 26) {
    case 0x00:
        Special(op);
        break;
    case 0x01: { // bltz, bgez and the two that link
        const bool taken = (S(r[rs]) < 0) != ((rt & 1) != 0);
        const uint32_t link = next;
        Branch(taken, m_current + 4 + (imm << 2));
        if ((rt & 0x1E) == 0x10) {
            Set(31, link);
        }
        break;
    }
    case 0x02:
        Branch(true, (pc & 0xF0000000) | (op & 0x3FFFFFF) << 2);
        break;
    case 0x03:
        v = next;
        Branch(true, (pc & 0xF0000000) | (op & 0x3FFFFFF) << 2);
        Set(31, v);
        break;
    case 0x04:
        Branch(r[rs] == r[rt], m_current + 4 + (imm << 2));
        break;
    case 0x05:
        Branch(r[rs] != r[rt], m_current + 4 + (imm << 2));
        break;
    case 0x06:
        Branch(S(r[rs]) <= 0, m_current + 4 + (imm << 2));
        break;
    case 0x07:
        Branch(S(r[rs]) > 0, m_current + 4 + (imm << 2));
        break;
    case 0x08: // addi
        if (~(r[rs] ^ imm) & (r[rs] ^ address) & 0x80000000) {
            Raise(kOverflow);
        } else {
            Set(rt, address);
        }
        break;
    case 0x09:
        Set(rt, address);
        break;
    case 0x0A:
        Set(rt, S(r[rs]) < S(imm));
        break;
    case 0x0B:
        Set(rt, r[rs] < imm);
        break;
    case 0x0C:
        Set(rt, r[rs] & uimm);
        break;
    case 0x0D:
        Set(rt, r[rs] | uimm);
        break;
    case 0x0E:
        Set(rt, r[rs] ^ uimm);
        break;
    case 0x0F:
        Set(rt, uimm << 16);
        break;
    case 0x10:
        Coprocessor0(op);
        break;
    case 0x12:
        Coprocessor2(op);
        break;
    case 0x11:
    case 0x13:
        Raise(kUnusable, op >> 26 & 3);
        break;
    case 0x20:
        if (Load<1>(address, v, rt)) {
            Delay(rt, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(v))));
            m_loadReg = rt;
        }
        break;
    case 0x21:
        if (Load<2>(address, v, rt)) {
            Delay(rt, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(v))));
            m_loadReg = rt;
        }
        break;
    case 0x23:
        if (Load<4>(address, v, rt)) {
            Delay(rt, v);
            m_loadReg = rt;
        }
        break;
    case 0x24:
        if (Load<1>(address, v, rt)) {
            Delay(rt, v);
            m_loadReg = rt;
        }
        break;
    case 0x25:
        if (Load<2>(address, v, rt)) {
            Delay(rt, v);
            m_loadReg = rt;
        }
        break;
    case 0x22:   // lwl
    case 0x26: { // lwr: these see a load still on its way to the register
        const uint32_t old = m_load.reg == rt ? m_load.value : r[rt];
        if (Load<4>(address & ~3u, v, rt)) {
            const int shift = static_cast<int>(address & 3) * 8;
            Delay(rt, op >> 26 == 0x22 ? (old & (0x00FFFFFFu >> shift)) | v << (24 - shift)
                                       : (old & (0xFFFFFF00u << (24 - shift))) | v >> shift);
            m_loadReg = rt;
        }
        break;
    }
    case 0x28:
        Store<1>(address, r[rt]);
        break;
    case 0x29:
        Store<2>(address, r[rt]);
        break;
    case 0x2B:
        Store<4>(address, r[rt]);
        break;
    case 0x2A:   // swl
    case 0x2E: { // swr: only the bytes given are written
        const uint32_t base = address & ~3u, n = address & 3;
        if (op >> 26 == 0x2A) {
            for (uint32_t i = 0; i <= n; i++) {
                Store<1>(base + i, r[rt] >> ((3 - n + i) * 8));
            }
        } else {
            for (uint32_t i = n; i < 4; i++) {
                Store<1>(base + i, r[rt] >> ((i - n) * 8));
            }
        }
        break;
    }
    case 0x32: // lwc2
        if (Load<4>(address, v, 0)) {
            WaitGte();
            m_gteOld = gte.ReadData(rt);
            m_gteReg = rt;
            m_gteWritten = clock;
            gte.WriteData(rt, v);
        }
        break;
    case 0x3A: // swc2
        WaitGte(1);
        Store<4>(address, gte.ReadData(rt));
        break;
    default:
        Raise(kReserved);
        break;
    }

    // The load of the instruction before lands now, unless this one wrote or loaded the same register
    if (m_load.reg) {
        r[m_load.reg] = m_load.value;
    }
    m_load = m_nextLoad;
    m_nextLoad = {};
}

void R3000::Special(uint32_t op) {
    const int rs = op >> 21 & 31, rt = op >> 16 & 31, rd = op >> 11 & 31, shift = op >> 6 & 31;
    const uint32_t a = r[rs], b = r[rt];
    auto waitMul = [&] {
        if (clock < m_mulDone) {
            clock = m_mulDone;
        }
    };
    // A multiply is shorter the smaller its first operand
    auto mulClocks = [](uint32_t magnitude) {
        const int bits = 32 - std::countl_zero(magnitude);
        return bits <= 11 ? 7 : bits <= 20 ? 10 : 14;
    };
    switch (op & 0x3F) {
    case 0x00: Set(rd, b << shift); break;
    case 0x02: Set(rd, b >> shift); break;
    case 0x03: Set(rd, static_cast<uint32_t>(S(b) >> shift)); break;
    case 0x04: Set(rd, b << (a & 31)); break;
    case 0x06: Set(rd, b >> (a & 31)); break;
    case 0x07: Set(rd, static_cast<uint32_t>(S(b) >> (a & 31))); break;
    case 0x08: Branch(true, a); break;
    case 0x09: {
        const uint32_t link = next;
        Branch(true, a);
        Set(rd, link);
        break;
    }
    case 0x0C: Raise(kSyscall); break;
    case 0x0D: Raise(kBreak); break;
    case 0x10: waitMul(); Set(rd, hi); break;
    case 0x11: hi = a; break;
    case 0x12: waitMul(); Set(rd, lo); break;
    case 0x13: lo = a; break;
    case 0x18: {
        const int64_t p = static_cast<int64_t>(S(a)) * S(b);
        lo = static_cast<uint32_t>(p);
        hi = static_cast<uint32_t>(p >> 32);
        m_mulDone = clock + mulClocks(S(a) < 0 ? ~a : a);
        break;
    }
    case 0x19: {
        const uint64_t p = static_cast<uint64_t>(a) * b;
        lo = static_cast<uint32_t>(p);
        hi = static_cast<uint32_t>(p >> 32);
        m_mulDone = clock + mulClocks(a);
        break;
    }
    case 0x1A:
        if (b == 0) {
            lo = S(a) < 0 ? 1 : 0xFFFFFFFF;
            hi = a;
        } else if (a == 0x80000000 && b == 0xFFFFFFFF) {
            lo = a;
            hi = 0;
        } else {
            lo = static_cast<uint32_t>(S(a) / S(b));
            hi = static_cast<uint32_t>(S(a) % S(b));
        }
        m_mulDone = clock + 37;
        break;
    case 0x1B:
        lo = b ? a / b : 0xFFFFFFFF;
        hi = b ? a % b : a;
        m_mulDone = clock + 37;
        break;
    case 0x20: {
        const uint32_t sum = a + b;
        if (~(a ^ b) & (a ^ sum) & 0x80000000) {
            Raise(kOverflow);
        } else {
            Set(rd, sum);
        }
        break;
    }
    case 0x21: Set(rd, a + b); break;
    case 0x22: {
        const uint32_t sum = a - b;
        if ((a ^ b) & (a ^ sum) & 0x80000000) {
            Raise(kOverflow);
        } else {
            Set(rd, sum);
        }
        break;
    }
    case 0x23: Set(rd, a - b); break;
    case 0x24: Set(rd, a & b); break;
    case 0x25: Set(rd, a | b); break;
    case 0x26: Set(rd, a ^ b); break;
    case 0x27: Set(rd, ~(a | b)); break;
    case 0x2A: Set(rd, S(a) < S(b)); break;
    case 0x2B: Set(rd, a < b); break;
    default: Raise(kReserved); break;
    }
}

uint32_t R3000::ReadControl(int reg) const {
    switch (reg) {
    case 8: return badAddress;
    case 12: return status;
    case 13: return cause;
    case 14: return epc;
    case 15: return 2; // (which CPU it is)
    default: return reg < 16 ? debug[reg] : 0;
    }
}

void R3000::WriteControl(int reg, uint32_t value) {
    switch (reg) {
    case 12: status = value; break;
    case 13: cause = (cause & ~0x300u) | (value & 0x300); break;
    case 14: case 8: case 15: break;
    default:
        if (reg < 16) {
            debug[reg] = value;
        }
        break;
    }
}

void R3000::Coprocessor0(uint32_t op) {
    const int rt = op >> 16 & 31, rd = op >> 11 & 31;
    switch (op >> 21 & 31) {
    case 0x00: { // mfc0
        Delay(rt, ReadControl(rd));
        break;
    }
    case 0x04: // mtc0
        WriteControl(rd, r[rt]);
        break;
    case 0x10: // rfe
        if ((op & 0x3F) == 0x10) {
            status = (status & ~0xFu) | (status >> 2 & 0xF);
        } else {
            Raise(kReserved);
        }
        break;
    default:
        Raise(kReserved);
        break;
    }
}

void R3000::Coprocessor2(uint32_t op) {
    if (!(status & 1u << 30)) {
        Raise(kUnusable, 2);
        return;
    }
    const int rt = op >> 16 & 31, rd = op >> 11 & 31;
    WaitGte((op & 1u << 25) || (op >> 21 & 4) ? 0 : 1);
    if (op & 1u << 25) {
        m_gteDone = clock + gte.Run(op);
        return;
    }
    const int which = op >> 21 & 31, reg = which & 2 ? 32 + rd : rd;
    switch (which) {
    case 0x00:
    case 0x02:
        Delay(rt, reg == m_gteReg && clock - m_gteWritten <= 2 ? m_gteOld : which ? gte.ReadControl(rd) : gte.ReadData(rd));
        break;
    case 0x04:
    case 0x06:
        m_gteOld = which == 4 ? gte.ReadData(rd) : gte.ReadControl(rd);
        m_gteReg = reg;
        m_gteWritten = clock;
        which == 4 ? gte.WriteData(rd, r[rt]) : gte.WriteControl(rd, r[rt]);
        break;
    default: Raise(kReserved); break;
    }
}

// (for translated code, native.h)
template bool R3000::Load<1>(uint32_t, uint32_t &, int);
template bool R3000::Load<2>(uint32_t, uint32_t &, int);
template bool R3000::Load<4>(uint32_t, uint32_t &, int);
template void R3000::Store<1>(uint32_t, uint32_t);
template void R3000::Store<2>(uint32_t, uint32_t);
template void R3000::Store<4>(uint32_t, uint32_t);

} // namespace mare
