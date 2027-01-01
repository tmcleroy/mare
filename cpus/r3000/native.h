// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The games' own code, translated: translators/r3000/translate.py writes a C++ function for each of a program's routines (a unit), in
// terms of what is below, and that is what runs. Each instruction does what R3000::Step does, to the clock; what it is, which
// registers it has and whether it waits for the load before it was worked out when it was translated.
//
// A unit is entered at any of its instructions, for the board may stop the CPU at any clock. It is left when control leaves it,
// when time is up, and at the few instructions that are not translated (coprocessor 0, an access to a chip, a fault): the
// CPU's Step does that one.
//
// The program may load another over itself, so each unit has its words, and it runs only while the RAM holds them: they are looked at
// the first time it is entered after anything that may have changed them (R3000::CodeChanged). Code no unit is for is
// interpreted (run.cpp); R3000::Shares says how much time went by in which.
#pragma once

#include "r3000.h"

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace mare {

struct NativeUnit {
    uint32_t start;         // its first instruction, as the program calls it (the segment's bits too)
    uint32_t count;         // instructions
    const uint32_t *words;  // what they are
    bool (*run)(R3000 &cpu, uint32_t entry); // `entry`: the instruction, * 2, + 1 in a delay slot. True: Step does the next one
};
extern const NativeUnit *const kNativeUnits;
extern const size_t kNativeUnitCount;

// For the checks (boards/zn/checks/playthrough.cpp --missed): told of each unit that would be for the program counter if the memory had
// all of its words, while there is none that fits. What stands there is then to be translated too
extern void (*r3000Missed)(const R3000 &cpu, uint32_t start, uint32_t count);

// What changes at every instruction, out of the CPU while a unit runs
struct NativeRun {
    R3000 &c;
    uint32_t *const r;
    int64_t now;
    int64_t stop;
    uint8_t *const memory;
    const uint32_t mask, window;
    uint32_t at = 0, then, from;
    uint32_t under = 0;
    int waits, age;
    bool branched, slot, parted = false;

    explicit NativeRun(R3000 &cpu)
        : c(cpu), r(cpu.r), now(cpu.clock), stop(cpu.until), memory(cpu.ram), mask(cpu.ramMask), window(cpu.ramWindow), then(cpu.next), from(cpu.m_current), waits(cpu.m_loadReg),
          age(cpu.m_loadAge), branched(cpu.m_branch), slot(cpu.m_inDelay) {}

    static int32_t S(uint32_t v) { return static_cast<int32_t>(v); }
    static uint32_t Physical(uint32_t address) { return address < 0xC0000000 ? address & 0x1FFFFFFF : address; }

    void PutBack() {
        c.clock = now;
        c.pc = at;
        c.next = then;
        c.m_current = from;
        c.m_branch = branched;
        c.m_inDelay = slot;
        c.m_loadReg = waits;
        c.m_loadAge = age;
    }
    // Left before the instruction at `pc`; `step`: Step does that one
    bool Leave(uint32_t pc, bool step) {
        at = pc;
        then = pc + 4;
        branched = false;
        PutBack();
        return step;
    }
    // Before the one in a jump's delay slot (`then` is where the jump goes)
    bool LeaveSlot(uint32_t pc, bool step) {
        at = pc;
        branched = true;
        PutBack();
        return step;
    }
    // Behind it
    bool Jump() { return Leave(then, false); }
    // The cache's line for `pc`: filled from it on when it isn't there (R3000::FetchWord)
    void Fetch(uint32_t pc) {
        const uint32_t tag = pc & 0x1FFFFFF0, line = c.m_line[pc >> 4 & 0xFF];
        if ((line & ~0xFu) != tag || !(line >> (pc >> 2 & 3) & 1)) {
            c.m_line[pc >> 4 & 0xFF] = tag | ((line & ~0xFu) == tag ? line & 0xF : 0) | (0xFu << (pc >> 2 & 3) & 0xF);
            now = c.RamAt(std::max(now, c.m_busFree));
            c.m_busFree = now + 8;
            now += 5;
            c.m_page = R3000::kNoPage;
        }
    }
    // An instruction's own clock, after the load it waits for (`reads`: 1 rs, 2 rt)
    void Take(int rs, int rt, uint8_t reads) {
        if (waits) {
            c.WaitFor(now, waits, age, rs, rt, reads);
        }
        now++;
    }
    void Set(int reg, uint32_t value) {
        r[reg] = value;
        if (waits == reg) {
            waits = 0;
        }
    }
    static int64_t MulClocks(uint32_t magnitude) {
        const int bits = 32 - std::countl_zero(magnitude);
        return bits <= 11 ? 7 : bits <= 20 ? 10 : 14;
    }
    void Mult(uint32_t a, uint32_t b) {
        const int64_t p = static_cast<int64_t>(S(a)) * S(b);
        c.lo = static_cast<uint32_t>(p);
        c.hi = static_cast<uint32_t>(p >> 32);
        c.m_mulDone = now + MulClocks(S(a) < 0 ? ~a : a);
    }
    void Multu(uint32_t a, uint32_t b) {
        const uint64_t p = static_cast<uint64_t>(a) * b;
        c.lo = static_cast<uint32_t>(p);
        c.hi = static_cast<uint32_t>(p >> 32);
        c.m_mulDone = now + MulClocks(a);
    }
    void Div(uint32_t a, uint32_t b) {
        c.lo = b == 0 ? (S(a) < 0 ? 1 : 0xFFFFFFFF) : a == 0x80000000 && b == 0xFFFFFFFF ? a : static_cast<uint32_t>(S(a) / S(b));
        c.hi = b == 0 ? a : a == 0x80000000 && b == 0xFFFFFFFF ? 0 : static_cast<uint32_t>(S(a) % S(b));
        c.m_mulDone = now + 37;
    }
    void Divu(uint32_t a, uint32_t b) {
        c.lo = b ? a / b : 0xFFFFFFFF;
        c.hi = b ? a % b : a;
        c.m_mulDone = now + 37;
    }
    uint32_t Hi() {
        now = std::max(now, c.m_mulDone);
        return c.hi;
    }
    uint32_t Lo() {
        now = std::max(now, c.m_mulDone);
        return c.lo;
    }
    static bool AddOver(uint32_t a, uint32_t b) { return ~(a ^ b) & (a ^ (a + b)) & 0x80000000; }
    static bool SubOver(uint32_t a, uint32_t b) { return (a ^ b) & (a ^ (a - b)) & 0x80000000; }

    // RAM or the scratchpad, aligned: what the translated loads and stores are for
    template <int kSize> bool Mine(uint32_t to) const { return !(to & (kSize - 1)) && (to < window || to - 0x1F800000 < 0x400); }
    template <typename T> uint32_t Load(uint32_t to, int rs, int rt, uint8_t reads = 1) {
        T got;
        memcpy(&got, to < window ? memory + (to & mask) : c.scratch + (to & 0x3FF), sizeof got);
        Take(rs, rt, reads);
        if (to < window) {
            c.RamLoad(now, waits, age, rt, to);
        }
        waits = rt;
        return static_cast<uint32_t>(static_cast<int32_t>(got));
    }
    template <typename T> void Store(uint32_t to, uint32_t value, int rs, int rt) {
        const T v = static_cast<T>(value);
        Take(rs, rt, 3);
        if (to < window) {
            memcpy(memory + (to & mask), &v, sizeof v);
            c.RamStore(now, waits, to);
        } else {
            memcpy(c.scratch + (to & 0x3FF), &v, sizeof v);
        }
    }
    static uint32_t Left(uint32_t old, uint32_t got, uint32_t to) { // lwl
        const uint32_t shift = (to & 3) * 8;
        return (old & (0x00FFFFFFu >> shift)) | got << (24 - shift);
    }
    static uint32_t Right(uint32_t old, uint32_t got, uint32_t to) { // lwr
        const uint32_t shift = (to & 3) * 8;
        return (old & (0xFFFFFF00u << (24 - shift))) | got >> shift;
    }
    // A load's register changes after the next instruction; at once if that one has nothing to do with it, which is known (`clear`) but
    // behind a jump. `second`: a word's other part, whose first may be on its way. False: left with the load on its way
    bool Land(int reg, uint32_t value, bool clear, bool pair, bool second) {
        const bool was = second && parted;
        parted = pair;
        if (now < stop && (clear || pair)) {
            if (pair && !was) {
                under = r[reg];
            }
            r[reg] = value;
            r[0] = 0;
            return true;
        }
        if (was) {
            r[reg] = under;
        }
        c.m_load = {reg, value};
        return false;
    }
    // The same where the next instruction is the GTE's and has to do with the register, by its fields: a move to it gives the old value, one from
    // it into the same register throws the load away. The unit has that instruction a second time, for a load on its way (`held`)
    int heldReg = 0;
    uint32_t held = 0;
    bool Hold(int reg, uint32_t value) {
        parted = false;
        if (now >= stop) {
            c.m_load = {reg, value};
            return false;
        }
        heldReg = reg;
        held = value;
        return true;
    }
    void LandHeld() {
        r[heldReg] = held;
        heldReg = 0;
    }
    // (left before it after all: the load is on its way for the CPU's Step)
    bool DropHeld() {
        if (!heldReg) {
            return false;
        }
        c.m_load = {heldReg, held};
        heldReg = 0;
        return true;
    }
    static bool ForGte(int reg, uint32_t line) { return reg && line >> 26 == 0x12 && !Clear(line, reg) && ((line >> 21 & 31) >= 16 || !(line >> 21 & 25)); }
    uint32_t Word(uint32_t pc) const { return c.ProgramWord(pc); }
    static bool Pair(uint32_t line, int reg) {
        const uint32_t group = line >> 26;
        return (group == 0x22 || group == 0x26) && static_cast<int>(line >> 16 & 31) == reg && static_cast<int>(line >> 21 & 31) != reg;
    }
    // Whether it is a load into the same register that doesn't ask for its old value: the load before it is thrown away
    static bool Again(uint32_t line, int reg) {
        const uint32_t group = line >> 26;
        return reg && group >= 0x20 && group <= 0x25 && group != 0x22 && static_cast<int>(line >> 16 & 31) == reg && static_cast<int>(line >> 21 & 31) != reg;
    }
    static bool Clear(uint32_t line, int reg) {
        const uint32_t group = line >> 26;
        if (group == 2 || group == 3) { // (j, jal: no register but the last)
            return group == 2 || reg != 31;
        }
        if ((group & 0x37) == 0x32) { // (lwc2, swc2: the second is one of the GTE's)
            return static_cast<int>(line >> 21 & 31) != reg;
        }
        return line == 0 || (static_cast<int>(line >> 21 & 31) != reg && static_cast<int>(line >> 16 & 31) != reg && (line >> 26 || static_cast<int>(line >> 11 & 31) != reg) && (line >> 26 != 1 || reg != 31));
    }

    // What goes to a chip or a ROM, is not aligned, or is coprocessor 0's: the CPU's own, with everything put back for it. (`pc`: the
    // instruction, whose time Take has counted; `slot`: in a delay slot)
    void Lend(uint32_t pc, bool inSlot) {
        c.clock = now;
        c.m_loadReg = waits;
        c.m_loadAge = age;
        c.m_current = pc;
        c.m_inDelay = inSlot;
        c.m_branch = false;
        c.pc = inSlot ? then : pc + 4;
        c.next = c.pc + 4;
        c.m_raised = false;
        lentAge = c.m_codeAge;
    }
    void Return() {
        now = c.clock;
        waits = c.m_loadReg;
        age = c.m_loadAge;
        stop = c.until;
    }
    // Whether the unit may go on: no exception, nothing for the program to be interrupted by, no other program loaded
    bool Same() const { return !c.Interrupted() && c.m_codeAge == lentAge; }
    // False: an exception, and the CPU is at its handler
    template <typename T> bool ChipLoad(uint32_t address, uint32_t &v, uint32_t pc, bool inSlot, int rs, int rt, uint8_t reads = 1) {
        Take(rs, rt, reads);
        Lend(pc, inSlot);
        if (!c.Load<sizeof(T)>(address, v, rt)) {
            return false;
        }
        v = static_cast<uint32_t>(static_cast<int32_t>(static_cast<T>(v)));
        c.m_loadReg = rt;
        Return();
        return true;
    }
    template <typename T> bool ChipStore(uint32_t address, uint32_t value, uint32_t pc, bool inSlot, int rs, int rt) {
        Take(rs, rt, 3);
        Lend(pc, inSlot);
        c.Store<sizeof(T)>(address, value);
        if (c.m_raised) {
            return false;
        }
        Return();
        return true;
    }
    uint32_t ControlRead(int reg) {
        waits = 0; // (R3000::Delay)
        return c.ReadControl(reg);
    }
    void ControlWrite(int reg, uint32_t value) { c.WriteControl(reg, value); }
    void ReturnFromException() { c.status = (c.status & ~0xFu) | (c.status >> 2 & 0xF); }
    // syscall, break: always false
    bool Trap(uint32_t pc, bool inSlot, bool call, int rs, int rt) {
        Take(rs, rt, 3);
        Lend(pc, inSlot);
        c.Raise(call ? R3000::kSyscall : R3000::kBreak);
        return false;
    }
    // swl, swr: the bytes given, one by one
    bool StorePart(uint32_t address, uint32_t value, bool left, uint32_t pc, bool inSlot, int rs, int rt) {
        Take(rs, rt, 3);
        Lend(pc, inSlot);
        const uint32_t base = address & ~3u, part = address & 3;
        for (uint32_t i = left ? 0 : part; i <= (left ? part : 3); i++) {
            c.Store<1>(base + i, value >> ((left ? 3 - part + i : i - part) * 8));
        }
        if (c.m_raised) {
            return false;
        }
        Return();
        return true;
    }
    uint32_t lentAge = 0;
    // For a unit in ROM or run past the cache: each instruction comes over the bus, or from the cache a word at a time
    void FetchRom(uint32_t pc) {
        c.clock = now;
        c.pc = pc;
        c.FetchTime();
        now = c.clock;
    }

    // What the translator says of an access: rs | rt << 5 | these
    static constexpr uint32_t kClear = 1 << 10, kPair = 1 << 11, kSlot = 1 << 12, kAsk = 1 << 13, kHold = 1 << 14, kAgain = 1 << 15; // (kAsk: what is behind it is not known; kHold: Hold)
    // Behind the instruction at `pc`, which was in a delay slot or not; false, for the unit to say
    bool Onward(uint32_t pc, bool inSlot) { return inSlot ? Jump() : Leave(pc + 4, false); }
    // (the load thrown away by the one being done, which it is not if that one is a fault)
    int lostReg = 0;
    uint32_t lost = 0;
    // A whole load. False: the unit was left. (The time is looked at for the next instruction as well.)
    template <typename T> [[gnu::noinline]] bool Get(uint32_t address, uint32_t pc, uint32_t how) {
        const int rs = how & 31, rt = how >> 5 & 31;
        const bool inSlot = how & kSlot;
        const uint32_t to = Physical(address);
        const bool mine = Mine<sizeof(T)>(to);
        const int before = lostReg;
        lostReg = 0;
        uint32_t v;
        if (mine) {
            v = Load<T>(to, rs, rt);
        } else if (!ChipLoad<T>(address, v, pc, inSlot, rs, rt)) {
            if (before) {
                r[before] = lost;
            }
            return false;
        }
        bool clear = how & kClear, pair = how & kPair, again = how & kAgain;
        if (how & kAsk) {
            const uint32_t line = Word(inSlot ? then : pc + 4);
            clear = Clear(line, rt);
            pair = Pair(line, rt);
            again = Again(line, rt);
            if ((how & kHold) && !ForGte(rt, line)) {
                how &= ~kHold;
            }
        }
        if ((how & kHold) && (mine || Same())) {
            return Hold(rt, v) || Onward(pc, inSlot);
        }
        if (again && now < stop && (mine || Same())) {
            parted = false;
            lostReg = rt;
            lost = v;
            return true;
        }
        if (!Land(rt, v, clear, pair, false) || (!mine && !Same())) {
            return Onward(pc, inSlot);
        }
        return true;
    }
    // A whole store, the same
    template <typename T> [[gnu::noinline]] bool Put(uint32_t address, uint32_t value, uint32_t pc, uint32_t how) {
        const int rs = how & 31, rt = how >> 5 & 31;
        const bool inSlot = how & kSlot;
        const uint32_t to = Physical(address);
        if (Mine<sizeof(T)>(to)) {
            Store<T>(to, value, rs, rt);
        } else if (!ChipStore<T>(address, value, pc, inSlot, rs, rt)) {
            return false;
        } else if (!Same()) {
            return Onward(pc, inSlot);
        }
        return (!inSlot && now >= stop) ? Leave(pc + 4, false) : true;
    }
    // The time of `count` instructions in one line of the cache that only reckon with registers: what they reckon takes no part in it.
    // False: it runs out among them, and nothing was done (the unit does them one by one, up to there)
    bool Plain(const uint32_t *words, int count) {
        if (!waits && now + count <= stop) {
            now += count;
            return true;
        }
        return PlainBehindLoad(words, count);
    }
    [[gnu::noinline]] bool PlainBehindLoad(const uint32_t *words, int count) {
        const int64_t was = now;
        const int wasWaits = waits, wasAge = age;
        for (int i = 0; i < count; i++) {
            if (i && now >= stop) {
                now = was;
                waits = wasWaits;
                age = wasAge;
                return false;
            }
            const uint32_t w = words[i], group = w >> 26;
            Take(w >> 21 & 31, w >> 16 & 31, group ? 1 : 3);
            if (const int to = group ? w >> 16 & 31 : w >> 11 & 31; to && waits == to) {
                waits = 0;
            }
        }
        return true;
    }

    // The GTE
    bool GteOn() const { return c.status & 1u << 30; }
    void TakeGte(int rt, bool writes) {
        if (waits && writes && rt == waits && age == 0) {
            now = std::max(now, c.m_loadReady - 2);
        }
        if (waits) {
            c.WaitFor(now, waits, age, 0, rt, writes ? 2 : 0);
        }
        now++;
    }
    void Gte(uint32_t op) {
        now = std::max(now, c.m_gteDone);
        c.m_gteDone = now + c.gte.Run(op);
    }
    void GteWrite(int reg, uint32_t value) { // (32 up: control)
        now = std::max(now, c.m_gteDone);
        c.m_gteOld = reg < 32 ? c.gte.ReadData(reg) : c.gte.ReadControl(reg - 32);
        c.m_gteReg = reg;
        c.m_gteWritten = now;
        reg < 32 ? c.gte.WriteData(reg, value) : c.gte.WriteControl(reg - 32, value);
    }
    uint32_t GteRead(int reg) {
        now = std::max(now, c.m_gteDone + 1);
        waits = 0;
        return reg == c.m_gteReg && now - c.m_gteWritten <= 2 ? c.m_gteOld : reg < 32 ? c.gte.ReadData(reg) : c.gte.ReadControl(reg - 32);
    }
    void GteLoad(uint32_t to, int rs, int rt) {
        uint32_t got;
        memcpy(&got, memory + (to & mask), 4);
        Take(rs, rt, 1);
        c.RamLoad(now, waits, age, 0, to);
        GteWrite(rt, got);
    }
    void GteStore(uint32_t to, int rs, int rt) {
        Take(rs, rt, 1);
        now = std::max(now, c.m_gteDone + 1);
        const uint32_t v = c.gte.ReadData(rt);
        memcpy(memory + (to & mask), &v, 4);
        c.RamStore(now, waits, to);
    }
    bool ChipGteLoad(uint32_t address, uint32_t pc, bool inSlot, int rs, int rt) {
        uint32_t got;
        Take(rs, rt, 1);
        Lend(pc, inSlot);
        if (!c.Load<4>(address, got, 0)) {
            return false;
        }
        Return();
        GteWrite(rt, got);
        return true;
    }
    bool ChipGteStore(uint32_t address, uint32_t pc, bool inSlot, int rs, int rt) {
        Take(rs, rt, 1);
        now = std::max(now, c.m_gteDone + 1);
        Lend(pc, inSlot);
        c.Store<4>(address, c.gte.ReadData(rt));
        if (c.m_raised) {
            return false;
        }
        Return();
        return true;
    }

    // A branch back was taken: perhaps a loop that waits (waiting.cpp). True: it was looked at, and everything may be another
    bool Back(uint32_t pc, uint32_t to) {
        at = pc + 4;
        then = to;
        from = pc;
        branched = true;
        slot = false;
        if (at == c.m_lastBack ? !memcmp(r, c.m_lastR, sizeof c.r) : c.m_loops[(at >> 2 ^ at >> 6) % R3000::kLoops].pc == at) {
            PutBack();
            c.LoopedBack();
            return true;
        }
        if (at == c.m_lastBack) {
            memcpy(c.m_lastR, r, sizeof c.r);
        } else {
            c.m_lastBack = at;
            c.m_lastR[0] = 1;
        }
        return false;
    }
};

} // namespace mare

// The instruction at `pc`, come to from another: unless time is up
#define N_AT(pc) \
    if (n.now >= n.stop) { \
        x = pc; \
        goto leave; \
    } \
    n.Fetch(pc)
#define N_ROM(pc) \
    if (n.now >= n.stop) { \
        x = pc; \
        goto leave; \
    } \
    n.FetchRom(pc)
#define N_NEXT(pc) \
    if (n.now >= n.stop) { \
        x = pc; \
        goto leave; \
    }
