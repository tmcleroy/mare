// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// Intel's i960KB, the main processor of Sega's Model 2. An interpreter, and what translated code is made of: One does one
// instruction whose words it is given, so with constant words the compiler leaves only the instruction's work (ops.h).
//
// What each instruction does and the time it takes are from MAME's core (BSD-3-Clause, copyright Farfetch'd and R. Belmont:
// THIRD_PARTY_NOTICES.md), put right by Intel's Programmer's Reference Manual where sega-model2-mister's audit
// (docs/i960-intel-audit.md there) found the two to differ: cvtri rounds halves to even, addc and subc clear the third condition
// bit, dmovt and modi. The time is Intel's Appendix C with the bus, the instruction cache and the register sets it describes:
// docs/MODEL2.md, "The i960's time".
#pragma once

#include <algorithm>
#include <bit>
#include <cstdint>
#include <cstring>

namespace mare {

class Archive;

// What is not plain memory. A word at an address that ends in 0; `lanes` has FF for each byte that is asked for
struct I960Bus {
    virtual ~I960Bus() = default;
    virtual uint32_t ReadIo(uint32_t address, uint32_t lanes) = 0;
    virtual void WriteIo(uint32_t address, uint32_t value, uint32_t lanes) = 0;
};

class I960 {
public:
    explicit I960(I960Bus &b)
        : bus(b) {}

    // Memory it reaches directly, in pieces of 64 KB: null where the bus is asked
    static constexpr uint32_t kPages = 0x1400;
    const uint8_t *readPage[kPages] = {};
    uint8_t *writePage[kPages] = {};
    // (loads and stores of several words stay at one address in these two pieces of 16 KB: the coprocessor's FIFO, the timers)
    uint32_t fifo = 1, timers = 1;

    void Reset();
    // Instructions as long as they begin before `until`, or until Stop
    void Run(uint64_t until);
    // Ends Run after this instruction: what comes next has changed (a timer set, an interrupt let in)
    void Stop() { m_until = 0; }
    // The instruction being run can't be done yet: it is begun again at the next Run (from the bus)
    void Stall() {
        stalled = true;
        m_until = 0;
    }
    // The cycles each piece of 64 KB takes over a word beyond the bus's own (the board has a table the game fills in)
    uint8_t waits[kPages] = {};
    // One of the four interrupt lines
    void SetLine(unsigned line, bool on);

    uint32_t r[32] = {}; // 0-15 local (0 the previous frame, 1 the stack, 2 the return address), 16-31 global (31 the frame)
    double fp[4] = {};
    uint32_t ip = 0, pc = 0, ac = 0; // (the next instruction; process controls; arithmetic controls)
    uint32_t sat = 0, prcb = 0, icr = 0;
    uint64_t cycles = 0; // since power on
    bool stalled = false;
    uint64_t interpreted = 0, native = 0; // (instructions run in each way)
    uint32_t unknown = 0;                 // (the last word met that is no instruction known here, and where)
    uint32_t unknownAt = 0;

    // Translated code (ops.h): runs from `ip` on, and comes back where it has none or the time is up
    void (*translated)(I960 &) = nullptr;
    // (exploring: called before each instruction)
    void (*watch)(void *, I960 &, uint32_t op, uint32_t extra) = nullptr;
    void *watcher = nullptr;

    bool Stops() const { return cycles >= m_until; }

    // One instruction: where it is, its first word, and the second for those that have one. `ip` is already past the first
    [[gnu::always_inline]] inline void One(uint32_t at, uint32_t op, uint32_t extra);
    static bool HasExtra(uint32_t op) { return (op >> 24) >= 0x80 && (op & 0x1000) && ((op >> 10 & 15) == 5 || (op >> 10 & 15) >= 12); }

    uint32_t Fetch(uint32_t at) { return Read32(at); }

    void Serialize(Archive &ar);

    I960Bus &bus;

private:
    enum { PFP = 0, SP = 1, RIP = 2, G14 = 30, FP = 31 };
    static constexpr int kSets = 3; // (the frames kept on the chip beside the one in use)

    // --- time ---
    // What an instruction leaves for the next one's time: its result's register (32 none), and these
    enum : uint32_t { kNoResult = 32, kSetsCondition = 64, kStored = 128 };
    static constexpr uint32_t Group(uint32_t reg, unsigned n) { return ((1u << n) - 1) << (n == 1 ? reg : n == 2 ? reg & 30 : reg & 28); }
    static constexpr uint32_t Uses(uint32_t op);
    static constexpr uint32_t Leaves(uint32_t op);
    static constexpr bool IsStore(uint32_t kind) { return kind == 0x82 || kind == 0x8A || kind == 0x92 || kind == 0x9A || kind == 0xA2 || kind == 0xB2 || kind == 0xC2 || kind == 0xCA; }
    // (an address of one sum is ready in a cycle, one with an index or from `ip` in two)
    static constexpr uint32_t AddressTime(uint32_t op) { return !(op & 0x1000) || (op >> 10 & 15) == 4 || (op >> 10 & 15) == 12 || (op >> 10 & 15) == 13 ? 1 : 2; }
    [[gnu::always_inline]] inline void Fetched(uint32_t at);
    void FetchSlow(uint32_t at);
    void Fill(uint32_t line);
    void Purge();
    void WaitFor(uint32_t registers);
    static uint32_t MultiplyTime(uint32_t by) {
        const uint32_t bits = 32u - static_cast<uint32_t>(std::countl_zero(by));
        return bits <= 2 ? 9 : bits <= 4 ? 10 : bits <= 8 ? 11 : 11 + (bits * 10 - 80 + 23) / 24;
    }
    uint32_t Waits(uint32_t a) const { return waits[a >> 16 < kPages ? a >> 16 : kPages - 1]; }
    // A request on the bus from cycle `from` on: an address, the words with their waits, and a cycle to recover; four words at
    // the most, that do not cross 16 bytes. The time the last word is there
    [[gnu::always_inline]] inline uint64_t Request(uint64_t from, uint32_t a, unsigned words) {
        const uint64_t last = std::max(from, m_bus) + 1 + (words > 1 && (a & 15) + words * 4 > 16 ? 2 : 0) + words * (1 + Waits(a));
        m_bus = last + 1;
        return last;
    }
    // (three can be waiting; a fourth waits for the first to be done)
    [[gnu::always_inline]] inline void Queue(uint64_t until) {
        m_queue[m_next] = until;
        m_next = m_next == 2 ? 0 : m_next + 1;
    }
    [[gnu::always_inline]] inline void Loads(uint32_t op, uint32_t a, unsigned words, uint32_t to) {
        if (stalled) {
            return;
        }
        cycles = std::max(cycles, m_queue[m_next]);
        const uint64_t last = Request(cycles + AddressTime(op), a, words);
        Queue(last);
        cycles += AddressTime(op);
        m_pending |= Group(to, words);
        for (unsigned i = 0; i < words; i++) {
            m_there[(to + i) & 31] = last + 1;
        }
    }
    [[gnu::always_inline]] inline void Stores(uint32_t op, uint32_t a, unsigned words) {
        cycles = std::max(cycles, m_queue[m_next]);
        Queue(Request(cycles + AddressTime(op), a, words));
        cycles += 2;
    }
    void MoveSet(uint32_t frame) { // (a set of registers to or from memory: four quads, which hold everything up)
        for (uint32_t i = 0; i < 64; i += 16) {
            cycles = std::max(cycles, Request(cycles, frame + i, 4) + 1);
        }
    }

    // --- memory ---
    [[gnu::always_inline]] inline uint32_t Read32(uint32_t a) {
        if (a < kPages << 16 && !(a & 3)) [[likely]] {
            if (const uint8_t *p = readPage[a >> 16]) [[likely]] {
                uint32_t v;
                memcpy(&v, p + (a & 0xFFFF), 4);
                return v;
            }
        }
        return Read32Slow(a);
    }
    [[gnu::always_inline]] inline uint32_t Read16(uint32_t a) {
        if (a < kPages << 16 && !(a & 1)) [[likely]] {
            if (const uint8_t *p = readPage[a >> 16]) [[likely]] {
                uint16_t v;
                memcpy(&v, p + (a & 0xFFFF), 2);
                return v;
            }
        }
        return Read16Slow(a);
    }
    [[gnu::always_inline]] inline uint32_t Read8(uint32_t a) {
        if (a < kPages << 16) [[likely]] {
            if (const uint8_t *p = readPage[a >> 16]) [[likely]] {
                return p[a & 0xFFFF];
            }
        }
        return Read8Slow(a);
    }
    [[gnu::always_inline]] inline void Write32(uint32_t a, uint32_t v) {
        if (a < kPages << 16 && !(a & 3)) [[likely]] {
            if (uint8_t *p = writePage[a >> 16]) [[likely]] {
                memcpy(p + (a & 0xFFFF), &v, 4);
                return;
            }
        }
        Write32Slow(a, v);
    }
    [[gnu::always_inline]] inline void Write16(uint32_t a, uint32_t v) {
        if (a < kPages << 16 && !(a & 1)) [[likely]] {
            if (uint8_t *p = writePage[a >> 16]) [[likely]] {
                const uint16_t w = static_cast<uint16_t>(v);
                memcpy(p + (a & 0xFFFF), &w, 2);
                return;
            }
        }
        Write16Slow(a, v);
    }
    [[gnu::always_inline]] inline void Write8(uint32_t a, uint32_t v) {
        if (a < kPages << 16) [[likely]] {
            if (uint8_t *p = writePage[a >> 16]) [[likely]] {
                p[a & 0xFFFF] = static_cast<uint8_t>(v);
                return;
            }
        }
        Write8Slow(a, v);
    }
    uint32_t Read32Slow(uint32_t a);
    uint32_t Read16Slow(uint32_t a);
    uint32_t Read8Slow(uint32_t a);
    void Write32Slow(uint32_t a, uint32_t v);
    void Write16Slow(uint32_t a, uint32_t v);
    void Write8Slow(uint32_t a, uint32_t v);
    template <unsigned N> [[gnu::always_inline]] inline void LoadMany(uint32_t a, uint32_t to);
    template <unsigned N> [[gnu::always_inline]] inline void StoreMany(uint32_t a, uint32_t from);
    void ManySlow(uint32_t a, uint32_t reg, unsigned count, bool store);

    // --- what is too long to have in every place it is used ---
    void Call(uint32_t to, unsigned type, uint32_t stack);
    void Return();
    void ReturnFrame();
    void Interrupt(unsigned vector, unsigned level);
    void TakeWaiting();
    void TakePending();
    void Message(uint32_t at);
    void FlushRegisters();
    void ModifyProcess(uint32_t mask, uint32_t reg);
    void Unknown(uint32_t op);
    void Rare(uint32_t op); // (the instructions few games use, and the long floating ones)
    double RoundToInt(double v) const;
    static uint32_t ToInt32(double v);

    // --- operands ---
    static double Single(uint32_t v) {
        float f;
        memcpy(&f, &v, 4);
        return f;
    }
    static uint32_t Bits(double v) {
        const float f = static_cast<float>(v);
        uint32_t u;
        memcpy(&u, &f, 4);
        return u;
    }
    static double Double(uint64_t v) {
        double d;
        memcpy(&d, &v, 8);
        return d;
    }
    static uint64_t Bits64(double v) {
        uint64_t u;
        memcpy(&u, &v, 8);
        return u;
    }
    double Literal(uint32_t n) const { return n < 4 ? fp[n] : n == 0x16 ? 1.0 : 0.0; }
    [[gnu::always_inline]] uint32_t Src1(uint32_t op) const { return op & 0x800 ? op & 31 : r[op & 31]; }
    [[gnu::always_inline]] uint32_t Src2(uint32_t op) const { return op & 0x1000 ? op >> 14 & 31 : r[op >> 14 & 31]; }
    [[gnu::always_inline]] uint32_t &Dst(uint32_t op) { return r[op >> 19 & 31]; }
    [[gnu::always_inline]] double Src1F(uint32_t op) const { return op & 0x800 ? Literal(op & 31) : Single(r[op & 31]); }
    [[gnu::always_inline]] double Src2F(uint32_t op) const { return op & 0x1000 ? Literal(op >> 14 & 31) : Single(r[op >> 14 & 31]); }
    [[gnu::always_inline]] double Src1L(uint32_t op) const { return op & 0x800 ? Literal(op & 31) : Double(r[op & 30] | static_cast<uint64_t>(r[(op & 30) + 1]) << 32); }
    [[gnu::always_inline]] double Src2L(uint32_t op) const {
        return op & 0x1000 ? Literal(op >> 14 & 31) : Double(r[op >> 14 & 30] | static_cast<uint64_t>(r[(op >> 14 & 30) + 1]) << 32);
    }
    [[gnu::always_inline]] void SetF(uint32_t op, double v) {
        if (op & 0x2000) {
            fp[op >> 19 & 3] = v;
        } else {
            r[op >> 19 & 31] = Bits(v);
        }
    }
    [[gnu::always_inline]] void SetL(uint32_t op, double v) {
        if (op & 0x2000) {
            fp[op >> 19 & 3] = v;
        } else {
            const uint64_t u = Bits64(v);
            r[op >> 19 & 30] = static_cast<uint32_t>(u);
            r[(op >> 19 & 30) + 1] = static_cast<uint32_t>(u >> 32);
        }
    }
    [[gnu::always_inline]] void Set64(uint32_t op, uint64_t v) {
        r[op >> 19 & 31] = static_cast<uint32_t>(v);
        r[((op >> 19) + 1) & 31] = static_cast<uint32_t>(v >> 32);
    }
    [[gnu::always_inline]] uint32_t Address(uint32_t op, uint32_t extra) {
        const uint32_t base = op >> 14 & 31;
        if (!(op & 0x1000)) {
            return (op & 0x1FFF) + (op & 0x2000 ? r[base] : 0);
        }
        const uint32_t index = op & 31, scale = op >> 7 & 7;
        switch (op >> 10 & 15) {
        case 4: return r[base];
        case 5: ip += 4; return extra + ip;
        case 7: return r[base] + (r[index] << scale);
        case 12: ip += 4; return extra;
        case 13: ip += 4; return extra + r[base];
        case 14: ip += 4; return extra + (r[index] << scale);
        case 15: ip += 4; return extra + r[base] + (r[index] << scale);
        default: Unknown(op); return 0;
        }
    }
    [[gnu::always_inline]] void Condition(unsigned cc) { ac = (ac & ~7u) | cc; }
    [[gnu::always_inline]] void CompareO(uint32_t a, uint32_t b) { Condition(a < b ? 4 : a == b ? 2 : 1); }
    [[gnu::always_inline]] void CompareI(uint32_t a, uint32_t b) { Condition(static_cast<int32_t>(a) < static_cast<int32_t>(b) ? 4 : a == b ? 2 : 1); }
    [[gnu::always_inline]] void CompareF(double a, double b) { Condition(a < b ? 4 : a == b ? 2 : a > b ? 1 : 0); }
    [[gnu::always_inline]] static uint32_t Far(uint32_t op) { return static_cast<uint32_t>(static_cast<int32_t>(op << 8) >> 8) - 4; }
    [[gnu::always_inline]] static uint32_t Near(uint32_t op) { return static_cast<uint32_t>(static_cast<int32_t>(op << 19) >> 19) - 4; }
    // Condition n of eight: 0 none of the bits, otherwise any of n's
    [[gnu::always_inline]] bool Holds(unsigned n) const { return n ? ac & n : !(ac & 7); }

    uint64_t m_bus = 0;                                      // when the bus is free again
    uint64_t m_queue[3] = {}, m_there[32] = {};              // when the last three requests are done, and each register's load is
    uint64_t m_began = 0, m_lineDone = 0, m_lineAt[32] = {}; // (the last instruction; the line it is in; the first word of each line)
    uint32_t m_inLine = ~0u, m_lines[32] = {};                // the instruction cache: 32 lines of 16 bytes
    uint32_t m_next = 0, m_pending = 0, m_last = kNoResult;

    uint64_t m_until = 0;
    uint32_t m_at = 0;        // the instruction being run
    uint32_t m_sets[kSets][16] = {}, m_setFrame[kSets] = {}; // (the oldest first)
    int32_t m_depth = 0;
    bool m_waiting = false;   // an interrupt to take between two instructions
    uint32_t m_vector = 0, m_level = 0;
    bool m_line[4] = {};
    uint32_t m_part = 0;      // (a load or store of several words that had to stop: the words done)
    uint32_t m_partAt = 0;

    friend struct I960Code;
};

} // namespace mare
