// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Olivier Galibert
// The TMS57002's instructions (tms57002.h), in a header for its translated programs to be made of them.
#pragma once

#include "tms57002.h"

#include <algorithm>

namespace mare {

namespace {
enum : uint32_t { // (m_state)
    kInProgram = 0x01,
    kInCoefficients = 0x02,
    kHaveAddress = 0x04,
    kLoading = 0x18, // which the next word of a program load is: ST0, ST1, then the program
    kLoadSt1 = 0x08,
    kLoadProgram = 0x10,
    kIdle = 0x20,
    kReading = 0x40,
    kWriting = 0x80,
    kBranch = 0x100,
    kHost = 0x200,
    kUpdating = 0x400,
};
enum : uint32_t { // (status 0 and 1)
    kIncs = 0x000001,
    kSim = 0x000008,
    kWord = 0x004000,
    kSel = 0x008000,
    kMemory = 0x030000,
    kSt0Reset = 0x003FEF,
    kAov = 0x000001,
    kSfai = 0x000002,
    kSfao = 0x000004,
    kAovm = 0x000008,
    kMovm = 0x000020,
    kMov = 0x000040,
    kSfma = 0x000180,
    kSfmo = 0x001800,
    kRnd = 0x038000,
    kCrm = 0x0C0000,
    kDbp = 0x100000,
};
} // namespace

struct Tms57002::Operands {
    bool nextCa = false, nextId = false;
};

inline void Tms57002::MemoryStep() {
    const uint32_t address = m_xm;
    const bool word = m_st0 & kWord, bytes = m_st0 & kSel;
    const uint32_t part = bytes ? 0xFF : 0xF;
    const int bits = bytes ? 8 : 4, parts = (word ? 4 : 2) * (bytes ? 1 : 2);
    const int shift = (bytes ? 16 : 20) - static_cast<int>(address & static_cast<uint32_t>(parts - 1)) * bits;
    // (four bytes a word, three of them used: the fourth is never come to)
    bool done = shift == (word ? 0 : 8);
    uint8_t *cell = &m_memory[address & 0x3FFFF];
    if (m_state & kReading) {
        m_txrd = (m_txrd & ~(part << shift)) | (*cell & part) << shift;
        if (done) {
            m_xrd = word ? m_txrd : m_txrd &= 0xFFFF00;
            m_state &= ~kReading;
        }
    } else {
        *cell = static_cast<uint8_t>(m_xwr >> shift & part);
        if (done) {
            m_state &= ~kWriting;
        }
    }
    m_xm = done ? 0 : address + 1;
}

// The data word: named by the instruction, or by ID (which may step on), in the bank DBP says
[[gnu::always_inline]] inline uint32_t &Tms57002::Data(uint32_t opcode, Operands &o) {
    uint32_t base = m_id;
    if (!(opcode & 0x400)) {
        if (opcode & 0x100) {
            base = opcode & 0xFF;
        } else if (opcode & 0x80) {
            o.nextId = true;
        }
    } else if (opcode & 0x200) {
        o.nextId = true;
    }
    return m_st1 & kDbp ? m_d1[(base + m_ba1) & 0x1F] : m_d0[(base + m_ba0) & 0xFF];
}

[[gnu::always_inline]] inline uint8_t Tms57002::Coefficient(uint32_t opcode, Operands &o) {
    if (opcode & 0x400) {
        if (opcode & 0x100) {
            return opcode & 0xFF;
        }
        if (opcode & 0x80) {
            o.nextCa = true;
        }
    } else if (opcode & 0x200) {
        o.nextCa = true;
    }
    return m_ca;
}

inline uint32_t Tms57002::ReadCoefficient(uint8_t address) {
    if (m_sa == address && !Empty()) {
        m_state |= kUpdating;
    }
    if (m_state & kUpdating) { // (the host's new ones, taken over as the program comes to them)
        m_c[address] = m_update[m_updateTail];
        m_updateTail = (m_updateTail + 1) & 15;
        if (Empty()) {
            m_state &= ~kUpdating;
        }
        return m_c[address];
    }
    const uint32_t mode = m_st1 & kCrm, value = m_c[address];
    return mode == 0x40000 ? value & 0xFFFF0000 : mode == 0x80000 ? value << 16 : value;
}

inline uint32_t Tms57002::Accumulator() const {
    return m_st1 & kSfao ? m_a << 7 : m_a;
}

inline void Tms57002::SetAccumulator(int64_t value) {
    if (value < INT32_MIN || value > INT32_MAX) {
        m_st1 |= kAov;
        if (m_st1 & kAovm) {
            value = std::clamp<int64_t>(value, INT32_MIN, INT32_MAX);
        }
    }
    m_a = static_cast<uint32_t>(value);
}

namespace {
constexpr uint64_t kGuard[3] = {0xF800000000000, 0xFE00000000000, 0xFF80000000000};
bool Over(int64_t value, uint64_t guard) {
    const uint64_t top = static_cast<uint64_t>(value) & guard;
    return top && top != guard;
}
int64_t Limit(int64_t value) {
    return value & 0x8000000000000 ? static_cast<int64_t>(0xFFFF800000000000) : 0x00007FFFFFFFFFFF;
}
} // namespace

// The product register as it is given out: shifted, rounded, and held at its limits
inline int64_t Tms57002::MacOut() {
    static constexpr int kKept[8] = {0, 32, 24, 30, 16, 0, 0, 0};
    const int shift = static_cast<int>(m_st1 >> 11 & 3), kept = kKept[m_st1 >> 15 & 7];
    int64_t m = m_macRead;
    bool over = false;
    if (shift < 3) {
        over = Over(m, kGuard[shift]);
        m = static_cast<int64_t>(static_cast<uint64_t>(m) << (shift * 2));
    } else {
        m >>= 8;
    }
    if (kept) {
        m = (m + (int64_t{1} << (47 - kept))) & ~((int64_t{1} << (48 - kept)) - 1);
    }
    over = over || Over(m, kGuard[0]);
    if (over) {
        m_st1 |= kMov;
        if (m_st1 & kMovm) {
            m = Limit(m);
        }
    }
    return m;
}

inline int64_t Tms57002::MacChecked() {
    const uint32_t shift = m_st1 >> 11 & 3;
    if (shift < 3 && Over(m_macRead, kGuard[shift])) {
        m_st1 |= kMov;
        if (m_st1 & kMovm) {
            return Limit(m_macRead);
        }
    }
    return m_macRead;
}

inline int64_t Tms57002::MacIn() const {
    switch (m_st1 >> 7 & 3) {
    case 0: return m_mac;
    case 1: return static_cast<int64_t>(static_cast<uint64_t>(m_mac) << 2);
    case 2: return static_cast<int64_t>(static_cast<uint64_t>(m_mac) << 4);
    default: return m_mac >> 16;
    }
}

// (WORD: the instruction's, known when it is compiled in a translated program; kAnyWord: as `word` says)
template <uint32_t WORD>
[[gnu::always_inline]] inline void Tms57002::Category1(uint32_t word, Operands &o) {
    const uint32_t opcode = WORD != kAnyWord ? WORD : word;
    auto s = [](uint32_t v) { return static_cast<int64_t>(static_cast<int32_t>(v)); };
    auto d24 = [&]() -> uint32_t & { return Data(opcode, o); };
    auto d = [&] { return Data(opcode, o) << 8; };
    auto c = [&] { return ReadCoefficient(Coefficient(opcode, o)); };
    auto halved = [&] { return m_st1 & kSfai ? static_cast<uint32_t>(static_cast<int32_t>(d()) >> 1) : d(); };
    auto signedD = [&] { return static_cast<int64_t>(static_cast<int32_t>(d()) >> 8); };
    auto product = [&](uint32_t by, int64_t with, int shift) {
        m_creg = by;
        return s(by) * with >> shift;
    };
    switch (opcode >> 18) {
    case 0x01: // abs
        if (static_cast<int32_t>(m_a = Accumulator()) < 0) {
            m_a = 0u - m_a;
            if (static_cast<int32_t>(m_a) < 0) {
                m_st1 |= kAov;
            }
        }
        break;
    case 0x02: SetAccumulator(-static_cast<int64_t>(Accumulator())); break; // neg
    case 0x03: SetAccumulator(s(d()) + s(Accumulator())); break;           // add
    case 0x04: SetAccumulator(s(c()) + s(Accumulator())); break;
    case 0x05: {
        const int64_t v = s(halved());
        SetAccumulator(v + (MacOut() >> 16));
        break;
    }
    case 0x06: {
        const int64_t v = s(c());
        SetAccumulator(v + (MacOut() >> 16));
        break;
    }
    case 0x07: SetAccumulator(s(d()) + s(c())); break;
    case 0x09: SetAccumulator(s(d()) - s(Accumulator())); break; // sub
    case 0x0A: SetAccumulator(s(c()) - s(Accumulator())); break;
    case 0x0B: {
        const int64_t v = s(halved());
        SetAccumulator(v - (MacOut() >> 16));
        break;
    }
    case 0x0C: {
        const int64_t v = s(c());
        SetAccumulator(v - (MacOut() >> 16));
        break;
    }
    case 0x0D: SetAccumulator(s(d()) - s(c())); break;
    case 0x11: m_a = halved(); break; // lacd
    case 0x12: m_a = c(); break;      // lacc
    case 0x14: m_a &= halved(); break;
    case 0x15: m_a &= c(); break;
    case 0x16: m_a = halved() & c(); break;
    case 0x17: m_a |= halved(); break;
    case 0x18: m_a |= c(); break;
    case 0x19: m_a = halved() | c(); break;
    case 0x21: m_mac = product(c(), signedD(), 7); break; // mpy
    case 0x22: m_mac = product(c(), s(Accumulator()), 15); break;
    case 0x24: m_mac = MacIn() + product(c(), signedD(), 7); break; // mac
    case 0x25: m_mac = MacIn() + product(Accumulator(), signedD(), 7); break;
    case 0x26: m_mac = MacIn() + product(c(), s(Accumulator()), 15); break;
    case 0x28: m_mac = product(c(), d24(), 7); break; // mpyu
    case 0x29: m_mac = MacIn() + product(c(), d24(), 7); break; // macu
    case 0x2A: m_mac = MacIn() + product(Accumulator(), d24(), 7); break;
    case 0x2E: m_mac = MacIn() + product(c(), s(Accumulator()), 14); break; // macs
    case 0x31: m_macWrite = m_mac = s(d()) * 65536; break;                 // lmhd
    case 0x32: m_macWrite = m_mac = (m_mac & ~int64_t{0xFFFFFF}) | d24(); break;
    case 0x33: m_macWrite = m_mac = s(c()) * 65536; break; // lmhc
    case 0x34: m_mac = (m_mac & 0x8000000000000) | (static_cast<int64_t>(static_cast<uint64_t>(m_mac) << 1) & 0x7FFFFFFFFFFFF); break;
    case 0x35: m_mac = (m_mac & 0x8000000000000) | (m_mac >> 1 & 0x7FFFFFFFFFFFF); break;
    case 0x38: { // wre
        uint32_t &data = d24();
        const uint8_t at = Coefficient(opcode, o);
        if (!(m_state & (kReading | kWriting))) {
            m_xwr = data;
            StartMemory(ReadCoefficient(at));
            m_state |= kWriting;
        }
        break;
    }
    case 0x39: { // rde
        const uint8_t at = Coefficient(opcode, o);
        if (!(m_state & (kReading | kWriting))) {
            StartMemory(ReadCoefficient(at));
            m_state |= kReading;
        }
        break;
    }
    default: break;
    }
}

template <uint32_t WORD>
[[gnu::always_inline]] inline void Tms57002::Category2Before(uint32_t word, Operands &o) {
    const uint32_t opcode = WORD != kAnyWord ? WORD : word;
    const uint32_t op = opcode >> 11 & 0x7F;
    switch (op) {
    case 0x01: m_c[Coefficient(opcode, o)] = Accumulator(); break;     // sacc
    case 0x02: Data(opcode, o) = Accumulator() >> 8; break;            // sacd
    case 0x03: Data(opcode, o) = MacOut() >> 24 & 0xFFFFFF; break;     // smhd
    case 0x05: m_c[Coefficient(opcode, o)] = static_cast<uint32_t>(MacOut() >> 16); break; // smhc
    case 0x06: Data(opcode, o) = MacChecked() >> 24 & 0xFFFF00; break; // slmh
    case 0x07: Data(opcode, o) = MacChecked() >> 8 & 0xFFFFFF; break;  // slml
    case 0x08: m_ca = static_cast<uint8_t>(Accumulator() >> 24); break;
    case 0x09: m_id = static_cast<uint8_t>(Accumulator() >> 24); break;
    case 0x0F: Data(opcode, o) = m_xrd; break; // srbd
    case 0x10: case 0x11: case 0x12: case 0x13: Data(opcode, o) = m_in[op & 3]; break; // dis
    case 0x20: case 0x21: case 0x22: case 0x23: m_out[op & 3] = MacOut() >> 24 & 0xFFFFFF; break; // domh
    case 0x31: { // lpc
        const uint8_t at = Coefficient(opcode, o);
        if (!(m_state & kHost)) {
            const uint32_t value = ReadCoefficient(at);
            for (int i = 0; i < 4; i++) {
                m_host[i] = static_cast<uint8_t>(value >> (24 - i * 8));
            }
            m_hostAt = 0;
            m_state |= kHost;
        }
        break;
    }
    default: break;
    }
}

// (the settings, which count from the next instruction on)
template <uint32_t WORD>
[[gnu::always_inline]] inline void Tms57002::Category2After(uint32_t word) {
    const uint32_t opcode = WORD != kAnyWord ? WORD : word;
    const uint32_t op = opcode >> 11 & 0x7F;
    auto field = [this](uint32_t bits, uint32_t value) { m_st1 = (m_st1 & ~bits) | value; };
    switch (op) {
    case 0x3A: field(kMov, 0); break;
    case 0x3C: field(kAovm, 0); break;
    case 0x3D: field(kAovm, kAovm); break;
    case 0x40: field(kMovm, 0); break;
    case 0x41: field(kMovm, kMovm); break;
    case 0x44: field(kDbp, 0); break;
    case 0x45: field(kDbp, kDbp); break;
    case 0x48: case 0x49: case 0x4A: case 0x4B: field(kCrm, (op & 3) << 18); break;
    case 0x50: field(kSfao, 0); break;
    case 0x51: field(kSfao, kSfao); break;
    case 0x54: field(kSfai, 0); break;
    case 0x55: field(kSfai, kSfai); break;
    case 0x58: case 0x59: case 0x5A: case 0x5B: field(kSfma, (op & 3) << 7); break;
    case 0x60: case 0x61: case 0x62: case 0x63: field(kSfmo, (op & 3) << 11); break;
    case 0x68: case 0x69: case 0x6A: case 0x6B: case 0x6C: case 0x6D: case 0x6E: case 0x6F: field(kRnd, (op & 7) << 15); break;
    default: break;
    }
}

template <uint32_t WORD>
[[gnu::always_inline]] inline void Tms57002::Category3(uint32_t word) {
    const uint32_t opcode = WORD != kAnyWord ? WORD : word;
    const uint8_t to = opcode & 0xFF;
    bool branch = false;
    switch (opcode >> 11 & 0x7F) {
    case 0x08: m_state |= kIdle; break;
    case 0x10: m_repeatNext = to; break; // rptk
    case 0x18: m_ca = to; break;
    case 0x20: m_id = to; break;
    case 0x40: // lcac
        if (static_cast<int32_t>(m_a) >= 0) {
            m_ca = to;
        }
        break;
    case 0x48: branch = true; break;
    case 0x50: branch = static_cast<int32_t>(m_a) > 0; break;
    case 0x58: branch = static_cast<int32_t>(m_a) < 0; break;
    case 0x60: branch = m_a != 0; break;
    case 0x78:
        branch = m_st1 & kAov;
        m_st1 &= ~kAov;
        break;
    default: break;
    }
    if (branch) {
        m_pc = to;
        m_state |= kBranch;
    }
}

template <uint32_t WORD>
[[gnu::always_inline]] inline void Tms57002::Instruction(uint32_t word) {
    const uint32_t opcode = WORD != kAnyWord ? WORD : word;
    if (m_state & (kReading | kWriting)) {
        MemoryStep();
    }
    m_macRead = m_macWrite;
    m_macWrite = m_mac;
    if ((opcode & 0xFC0000) == 0xFC0000) {
        Category3<WORD>(opcode);
        return;
    }
    Operands o;
    const uint32_t second = opcode >> 11 & 0x7F; // (most have only one half)
    if (second && second < 0x3A) {
        Category2Before<WORD>(opcode, o);
    }
    if (opcode >> 18) {
        Category1<WORD>(opcode, o);
    }
    if (second >= 0x3A) {
        Category2After<WORD>(opcode);
    }
    m_ca = static_cast<uint8_t>(m_ca + o.nextCa);
    m_id = static_cast<uint8_t>(m_id + o.nextId);
}

// An instruction, and what is next
template <uint32_t WORD>
[[gnu::always_inline]] inline void Tms57002::One(uint32_t word) {
    Instruction<WORD>(word);
    if (m_repeat) {
        m_repeat--;
    } else if (m_state & kBranch) {
        m_state &= ~kBranch;
    } else {
        m_pc++;
    }
    if (m_repeatNext) {
        m_repeat = m_repeatNext;
        m_repeatNext = 0;
    }
}

// What a translated program may do
struct TranslatedEffects {
    static bool Stops(const Tms57002 &c) {
        return c.m_budget <= 0 || (c.m_state & (kIdle | kInProgram));
    }
    static uint8_t At(const Tms57002 &c) {
        return c.m_pc;
    }
    template <uint32_t WORD> static void Do(Tms57002 &c) {
        c.m_budget--;
        c.One<WORD>(0);
    }
};

} // namespace mare
