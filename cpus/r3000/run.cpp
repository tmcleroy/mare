// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The CPU's fast way. Step() in r3000.cpp is what the processor does, one instruction at a time; this does the same, to the
// clock, for the instructions nearly all of a program is made of (sums, branches, loads and stores of RAM and the
// scratchpad, the GTE, run from RAM through the cache), with what changes at every one kept out of memory. At anything else it puts
// the state back as Step() would have left it, and Step() does that one. Built with R3000_STEPS it is not used at all: how the two
// are held against each other.
#include "native.h"

#include <algorithm>
#include <bit>
#ifdef R3000_STEPLOG
#include <cstdio>
#include <map>
#include <tuple>
#endif

namespace mare {
namespace {
constexpr uint32_t kIsolate = 1u << 16, kCacheOn = 1u << 11;

inline int32_t S(uint32_t v) {
    return static_cast<int32_t>(v);
}
inline uint32_t Physical(uint32_t address) {
    return address < 0xC0000000 ? address & 0x1FFFFFFF : address;
}
inline int64_t MulClocks(uint32_t magnitude) {
    const int bits = 32 - std::countl_zero(magnitude);
    return bits <= 11 ? 7 : bits <= 20 ? 10 : 14;
}
} // namespace

#ifdef R3000_STEPLOG
// What is left to Step, by kind (i an interrupt taken, l behind a load on its way, r a ROM's code, u code past the cache, e time as good as up:
// within kEdge clocks, s any other), place and instruction: how many, and their clocks
static void StepLog(char kind, uint32_t pc, uint32_t op, int64_t clocks) {
    struct Log {
        std::map<std::tuple<char, uint32_t, uint32_t>, std::pair<int64_t, long>> n;
        ~Log() {
            for (const auto &[k, v] : n) {
                fprintf(stderr, "step %c %08x %08x %lld in %ld\n", std::get<0>(k), std::get<1>(k), std::get<2>(k), static_cast<long long>(v.first), v.second);
            }
        }
    };
    static Log log;
    auto &at = log.n[{kind, pc, op}];
    at.first += clocks;
    at.second++;
}
#endif

#ifdef R3000_STEPLOG
// The clocks spent in RunFast by where it began, the instruction there and whether a branch had just been taken
static void FastLog(uint32_t pc, uint32_t op, bool branch, int64_t clocks) {
    struct Log {
        std::map<std::tuple<uint32_t, uint32_t, bool>, std::pair<int64_t, long>> n;
        ~Log() {
            for (const auto &[k, v] : n) {
                fprintf(stderr, "fast %08x %08x%s %lld in %ld\n", std::get<0>(k), std::get<1>(k), std::get<2>(k) ? " slot" : "", static_cast<long long>(v.first), v.second);
            }
        }
    };
    static Log log;
    auto &at = log.n[{pc, op, branch}];
    at.first += clocks;
    at.second++;
}
#endif

void R3000::Run() {
    m_timing.loop = nullptr;
    while (clock < until) {
#if !defined R3000_WATCH && !defined R3000_STEPS
        if (m_load.reg && HasNative() && !Interrupted() && !(pc & 3) && NativeRun::Clear(ProgramWord(pc), m_load.reg)) {
            r[m_load.reg] = m_load.value; // (time ran out behind a load the next instruction has nothing to do with)
            m_load = {};
        }
        if (!m_load.reg && !(pc & 3) && !(status & kIsolate) && !Interrupted()) {
            const int64_t from = clock;
            bool ran = false, step = true;
            if (HasNative()) {
                step = RunNative(ran);
                shares.native += clock - from;
            }
            if (!ran && pc < 0xA0000000 && (cacheControl & kCacheOn)) {
#ifdef R3000_STEPLOG
                const uint32_t first = pc, word = ProgramWord(pc);
                const bool branch = m_branch;
#endif
                step = RunFast();
                shares.interpreted += clock - from;
#ifdef R3000_STEPLOG
                FastLog(first, word, branch, clock - from);
#endif
            } else if (!ran) {
                step = true;
            }
            if (!step) {
                continue;
            }
        }
#endif
        const int64_t before = clock;
#ifdef R3000_STEPLOG
        constexpr int64_t kEdge = 16; // (a run of plain instructions is given up whole when time ends within it)
        const uint32_t place = pc, word = ProgramWord(pc);
        const char kind = Interrupted() ? 'i' : until - clock <= kEdge ? 'e' : m_load.reg ? 'l' : Physical(pc) >= ramWindow ? 'r' : !(cacheControl & kCacheOn) || pc >= 0xA0000000 ? 'u' : 's';
#endif
        Step();
#ifdef R3000_STEPLOG
        StepLog(kind, place, word, clock - before);
#endif
        shares.stepped += clock - before;
        shares.steps++;
        if (m_back) {
            m_back = false;
            LoopedBack();
        }
    }
    // (which of the last stores are over is all that matters of them: the same left behind, however the clock got here)
    for (int64_t &end : m_stores) {
        if (end < clock) {
            end = 0;
        }
    }
}

// Runs until `until` (false), or until the next instruction is one for Step() (true: that one is under way, its word fetched, and
// is run even if fetching it took until then)
bool R3000::RunFast() {
    int64_t now = clock;
    const int64_t stop = until; // (only the board brings it nearer, and the board is not asked for anything here)
    uint32_t at = pc, then = next, from = m_current;
    bool branched = m_branch, slot = m_inDelay, parted = false;
    uint32_t under = 0;
    int waits = m_loadReg, age = m_loadAge;
    uint8_t *const memory = ram;
    const uint32_t mask = ramMask, window = ramWindow;

    auto putBack = [&] {
        clock = now;
        pc = at;
        next = then;
        m_current = from;
        m_branch = branched;
        m_inDelay = slot;
        m_loadReg = waits;
        m_loadAge = age;
    };
#define SET(reg, value) \
    { \
        const uint32_t result = (value); \
        const int into = (reg); \
        r[into] = result; \
        r[0] = 0; \
        if (waits == into) { \
            waits = 0; \
        } \
        break; \
    }
#define BRANCH(taken, target) \
    { \
        branched = true; \
        if (taken) { \
            then = (target); \
            back = then <= from; \
        } \
        break; \
    }
// A load's register changes after the next instruction. If that one has nothing to do with it (its three fields say other
// registers) it may as well change now; if it might, or if there is no next one yet, Step() goes on from here. (A word read in
// two parts: the second sees the first's on its way, so that goes in now too; `under` is what the register had before)
#define LAND(reg, value) \
    { \
        const uint32_t v = (value); \
        const uint32_t line = Physical(at) < window ? *reinterpret_cast<const uint32_t *>(memory + (at & mask)) : ~0u; \
        const uint32_t group = line >> 26; \
        const bool second = parted; \
        parted = (group == 0x22 || group == 0x26) && static_cast<int>(line >> 16 & 31) == (reg) && static_cast<int>(line >> 21 & 31) != (reg); \
        if (now < stop && (parted || line == 0 || (static_cast<int>(line >> 21 & 31) != (reg) && static_cast<int>(line >> 16 & 31) != (reg) && \
                                                   (group || static_cast<int>(line >> 11 & 31) != (reg)) && (reg) != 31))) { \
            if (parted && !second) { \
                under = r[reg]; \
            } \
            r[reg] = v; \
            r[0] = 0; \
        } else { \
            if (second) { \
                r[reg] = under; \
            } \
            m_load = {reg, v}; \
            putBack(); \
            return false; \
        } \
    }
#define LOAD(bytes, value) \
    { \
        const uint32_t to = Physical(r[rs] + imm); \
        if (to & ((bytes) - 1)) { \
            goto hand; \
        } \
        uint32_t got = 0; \
        if (to < window) { \
            memcpy(&got, memory + (to & mask), bytes); \
        } else if (to - 0x1F800000 < 0x400) { \
            memcpy(&got, scratch + (to & 0x3FF), bytes); \
        } else { \
            goto hand; \
        } \
        TAKE; \
        if (to < window) { \
            RamLoad(now, waits, age, rt, to); \
        } \
        waits = rt; \
        LAND(rt, value) \
        break; \
    }
#define STORE(bytes) \
    { \
        const uint32_t to = Physical(r[rs] + imm); \
        if (to & ((bytes) - 1)) { \
            goto hand; \
        } \
        if (to < window) { \
            TAKE; \
            memcpy(memory + (to & mask), &r[rt], bytes); \
            RamStore(now, waits, to); \
        } else if (to - 0x1F800000 < 0x400) { \
            TAKE; \
            memcpy(scratch + (to & 0x3FF), &r[rt], bytes); \
        } else { \
            goto hand; \
        } \
        break; \
    }
// The instruction is this function's: what Step() does before it looks at which it is
#define TAKE \
    if (waits) { \
        WaitFor(now, waits, age, rs, rt, kReads[op >> 26]); \
    } \
    now++; \
    from = at; \
    slot = branched; \
    branched = false; \
    at = then; \
    then += 4

    while (now < stop) {
        const uint32_t address = at & 0x1FFFFFFF;
        const uint32_t line = m_line[at >> 4 & 0xFF];
        if (address >= window || (at & 3) || at >= 0xA0000000) {
            goto hand;
        }
        if ((line & ~0xFu) != (address & ~0xFu) || !(line >> (at >> 2 & 3) & 1)) {
            // (FetchWord: the line is filled from this word on)
            const uint32_t tag = address & ~0xFu, valid = 0xFu << (at >> 2 & 3) & 0xF;
            m_line[at >> 4 & 0xFF] = tag | ((line & ~0xFu) == tag ? line & 0xF : 0) | valid;
            now = RamAt(std::max(now, m_busFree));
            m_busFree = now + 8;
            now += 5;
            m_page = kNoPage;
        }
        uint32_t op;
        memcpy(&op, memory + (address & mask), 4);
        const int rs = op >> 21 & 31, rt = op >> 16 & 31, rd = op >> 11 & 31;
        const uint32_t imm = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(op)));
        const uint32_t a = r[rs], b = r[rt];
        bool back = false;
        switch (op >> 26 ? op >> 26 : 64 + (op & 63)) {
        case 64 + 0x00: TAKE; SET(rd, b << (op >> 6 & 31))
        case 64 + 0x02: TAKE; SET(rd, b >> (op >> 6 & 31))
        case 64 + 0x03: TAKE; SET(rd, static_cast<uint32_t>(S(b) >> (op >> 6 & 31)))
        case 64 + 0x04: TAKE; SET(rd, b << (a & 31))
        case 64 + 0x06: TAKE; SET(rd, b >> (a & 31))
        case 64 + 0x07: TAKE; SET(rd, static_cast<uint32_t>(S(b) >> (a & 31)))
        case 64 + 0x08: TAKE; BRANCH(true, a)
        case 64 + 0x09: {
            TAKE;
            const uint32_t link = then;
            branched = true;
            then = a;
            back = then <= from;
            SET(rd, link)
        }
        case 64 + 0x10: TAKE; now = std::max(now, m_mulDone); SET(rd, hi)
        case 64 + 0x11: TAKE; hi = a; break;
        case 64 + 0x12: TAKE; now = std::max(now, m_mulDone); SET(rd, lo)
        case 64 + 0x13: TAKE; lo = a; break;
        case 64 + 0x18: {
            TAKE;
            const int64_t p = static_cast<int64_t>(S(a)) * S(b);
            lo = static_cast<uint32_t>(p);
            hi = static_cast<uint32_t>(p >> 32);
            m_mulDone = now + MulClocks(S(a) < 0 ? ~a : a);
            break;
        }
        case 64 + 0x19: {
            TAKE;
            const uint64_t p = static_cast<uint64_t>(a) * b;
            lo = static_cast<uint32_t>(p);
            hi = static_cast<uint32_t>(p >> 32);
            m_mulDone = now + MulClocks(a);
            break;
        }
        case 64 + 0x1A:
            if (b == 0 || (a == 0x80000000 && b == 0xFFFFFFFF)) {
                goto hand;
            }
            TAKE;
            lo = static_cast<uint32_t>(S(a) / S(b));
            hi = static_cast<uint32_t>(S(a) % S(b));
            m_mulDone = now + 37;
            break;
        case 64 + 0x1B:
            if (b == 0) {
                goto hand;
            }
            TAKE;
            lo = a / b;
            hi = a % b;
            m_mulDone = now + 37;
            break;
        case 64 + 0x20: // add, sub: only while they do not overflow
            if (~(a ^ b) & (a ^ (a + b)) & 0x80000000) {
                goto hand;
            }
            [[fallthrough]];
        case 64 + 0x21: TAKE; SET(rd, a + b)
        case 64 + 0x22:
            if ((a ^ b) & (a ^ (a - b)) & 0x80000000) {
                goto hand;
            }
            [[fallthrough]];
        case 64 + 0x23: TAKE; SET(rd, a - b)
        case 64 + 0x24: TAKE; SET(rd, a & b)
        case 64 + 0x25: TAKE; SET(rd, a | b)
        case 64 + 0x26: TAKE; SET(rd, a ^ b)
        case 64 + 0x27: TAKE; SET(rd, ~(a | b))
        case 64 + 0x2A: TAKE; SET(rd, S(a) < S(b))
        case 64 + 0x2B: TAKE; SET(rd, a < b)
        case 0x01: {
            TAKE;
            const bool taken = (S(a) < 0) != ((rt & 1) != 0);
            const uint32_t link = then;
            branched = true;
            if (taken) {
                then = from + 4 + (imm << 2);
                back = then <= from;
            }
            if ((rt & 0x1E) == 0x10) {
                SET(31, link)
            }
            break;
        }
        case 0x02: TAKE; BRANCH(true, (at & 0xF0000000) | (op & 0x3FFFFFF) << 2)
        case 0x03: {
            TAKE;
            const uint32_t link = then;
            branched = true;
            then = (at & 0xF0000000) | (op & 0x3FFFFFF) << 2;
            back = then <= from;
            SET(31, link)
        }
        case 0x04: TAKE; BRANCH(a == b, from + 4 + (imm << 2))
        case 0x05: TAKE; BRANCH(a != b, from + 4 + (imm << 2))
        case 0x06: TAKE; BRANCH(S(a) <= 0, from + 4 + (imm << 2))
        case 0x07: TAKE; BRANCH(S(a) > 0, from + 4 + (imm << 2))
        case 0x08:
            if (~(a ^ imm) & (a ^ (a + imm)) & 0x80000000) {
                goto hand;
            }
            [[fallthrough]];
        case 0x09: TAKE; SET(rt, a + imm)
        case 0x0A: TAKE; SET(rt, S(a) < S(imm))
        case 0x0B: TAKE; SET(rt, a < imm)
        case 0x0C: TAKE; SET(rt, a & (op & 0xFFFF))
        case 0x0D: TAKE; SET(rt, a | (op & 0xFFFF))
        case 0x0E: TAKE; SET(rt, a ^ (op & 0xFFFF))
        case 0x0F: TAKE; SET(rt, op << 16)
        case 0x20: LOAD(1, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(got))))
        case 0x21: LOAD(2, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(got))))
        case 0x23: LOAD(4, got)
        case 0x24: LOAD(1, got)
        case 0x25: LOAD(2, got)
        case 0x22:   // lwl
        case 0x26: { // lwr
            const uint32_t to = Physical(a + imm), word = to & ~3u;
            uint32_t got;
            if (word < window) {
                memcpy(&got, memory + (word & mask), 4);
            } else if (word - 0x1F800000 < 0x400) {
                memcpy(&got, scratch + (word & 0x3FF), 4);
            } else {
                goto hand;
            }
            TAKE;
            if (word < window) {
                RamLoad(now, waits, age, rt, word);
            }
            waits = rt;
            const int shift = static_cast<int>(to & 3) * 8;
            LAND(rt, op >> 26 == 0x22 ? (b & (0x00FFFFFFu >> shift)) | got << (24 - shift) : (b & (0xFFFFFF00u << (24 - shift))) | got >> shift)
            break;
        }
        case 0x32: { // lwc2
            const uint32_t to = Physical(a + imm);
            if (to >= window || (to & 3)) {
                goto hand;
            }
            uint32_t got;
            memcpy(&got, memory + (to & mask), 4);
            TAKE;
            RamLoad(now, waits, age, 0, to);
            now = std::max(now, m_gteDone);
            m_gteOld = gte.ReadData(rt);
            m_gteReg = rt;
            m_gteWritten = now;
            gte.WriteData(rt, got);
            break;
        }
        case 0x3A: { // swc2
            const uint32_t to = Physical(a + imm);
            if (to >= window || (to & 3)) {
                goto hand;
            }
            TAKE;
            now = std::max(now, m_gteDone + 1);
            const uint32_t v = gte.ReadData(rt);
            memcpy(memory + (to & mask), &v, 4);
            RamStore(now, waits, to);
            break;
        }
        case 0x12: { // the GTE
            if (!(status & 1u << 30) || (!(rs & 0x10) && (rs & ~6))) {
                goto hand;
            }
            const bool writes = (rs & 0x1C) == 4;
            if (waits && writes && rt == waits && age == 0) { // (one right behind the load waits, and gets the old value)
                now = std::max(now, m_loadReady - 2);
            }
            if (waits) {
                WaitFor(now, waits, age, rs, rt, writes ? 2 : 0);
            }
            now++;
            from = at;
            slot = branched;
            branched = false;
            at = then;
            then += 4;
            if (rs & 0x10) {
                now = std::max(now, m_gteDone);
                m_gteDone = now + gte.Run(op);
            } else if (writes) {
                now = std::max(now, m_gteDone);
                m_gteOld = rs == 4 ? gte.ReadData(rd) : gte.ReadControl(rd);
                m_gteReg = rs == 4 ? rd : 32 + rd;
                m_gteWritten = now;
                rs == 4 ? gte.WriteData(rd, b) : gte.WriteControl(rd, b);
            } else {
                now = std::max(now, m_gteDone + 1);
                const int reg = rs ? 32 + rd : rd;
                waits = 0;
                LAND(rt, reg == m_gteReg && now - m_gteWritten <= 2 ? m_gteOld : rs ? gte.ReadControl(rd) : gte.ReadData(rd))
            }
            break;
        }
        case 0x28: STORE(1)
        case 0x29: STORE(2)
        case 0x2B: STORE(4)
        default:
            goto hand;
        }
        if (slot && HasNative()) { // (there may be translated code where it went)
            break;
        }
        if (back) {
            if (at == m_lastBack ? !memcmp(r, m_lastR, sizeof r) : m_loops[(at >> 2 ^ at >> 6) % kLoops].pc == at) {
                putBack();
                LoopedBack();
                now = clock;
                waits = m_loadReg;
                age = m_loadAge;
                at = pc;
                then = next;
                from = m_current;
                branched = m_branch;
                slot = m_inDelay;
                if (m_load.reg) {
                    return false;
                }
            } else if (at == m_lastBack) {
                memcpy(m_lastR, r, sizeof r);
            } else {
                m_lastBack = at;
                m_lastR[0] = 1;
            }
        }
    }
    putBack();
    return false;
hand:
    putBack();
    return true;
#undef SET
#undef BRANCH
#undef LAND
#undef LOAD
#undef STORE
#undef TAKE
}

} // namespace mare
