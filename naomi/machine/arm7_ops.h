// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// What each of the ARM7's instructions does. The interpreter (arm7.cpp) gives it the word it read; a sound driver
// translated to C++ (tools/translate_arm.py) gives it the word as a constant, so that what the instruction is and what
// it works on are settled when it is compiled: the two cannot differ in what an instruction does or how long it takes.
#pragma once

#include "arm7.h"

#include <cstring>

namespace naomicomp {

namespace arm {
    enum : uint32_t {
        kN = 1u << 31,
        kZ = 1u << 30,
        kC = 1u << 29,
        kV = 1u << 28,
        kI = 1u << 7,
        kF = 1u << 6,
        kModeUsr = 0x10,
        kModeFiq = 0x11,
        kModeIrq = 0x12,
        kModeSvc = 0x13,
        kModeAbt = 0x17,
        kModeUnd = 0x1B,
        kModeSys = 0x1F,
    };
    inline uint32_t Ror(uint32_t v, unsigned n) {
        n &= 31;
        return n ? (v >> n) | (v << (32 - n)) : v;
    }
} // namespace arm

using namespace arm;

[[gnu::always_inline]] inline int Arm7::Bank(uint32_t mode) {
    switch (mode & 0x1F) {
    case kModeFiq: return 1;
    case kModeIrq: return 2;
    case kModeSvc: return 3;
    case kModeAbt: return 4;
    case kModeUnd: return 5;
    default: return 0;
    }
}

[[gnu::always_inline]] inline void Arm7::SetMode(uint32_t mode) {
    const uint32_t old = cpsr & 0x1F;
    if (old == (mode & 0x1F)) {
        return;
    }
    const int from = Bank(old), to = Bank(mode);
    // r8-r12: FIQ has its own
    if ((old == kModeFiq) != ((mode & 0x1F) == kModeFiq)) {
        uint32_t *save = old == kModeFiq ? m_fiqR8 : m_usrR8;
        const uint32_t *load = old == kModeFiq ? m_usrR8 : m_fiqR8;
        for (int i = 0; i < 5; i++) {
            save[i] = r[8 + i];
            r[8 + i] = load[i];
        }
    }
    m_r13[from] = r[13];
    m_r14[from] = r[14];
    r[13] = m_r13[to];
    r[14] = m_r14[to];
    cpsr = (cpsr & ~0x1Fu) | (mode & 0x1F);
}

[[gnu::always_inline]] inline void Arm7::SetCpsr(uint32_t value) {
    SetMode(value & 0x1F);
    cpsr = value;
}

[[gnu::always_inline]] inline uint32_t &Arm7::Spsr() {
    return m_spsr[Bank(cpsr)];
}

[[gnu::always_inline]] inline bool Arm7::Condition(uint32_t cond) const {
    const bool n = cpsr & kN, z = cpsr & kZ, c = cpsr & kC, v = cpsr & kV;
    switch (cond) {
    case 0x0: return z;
    case 0x1: return !z;
    case 0x2: return c;
    case 0x3: return !c;
    case 0x4: return n;
    case 0x5: return !n;
    case 0x6: return v;
    case 0x7: return !v;
    case 0x8: return c && !z;
    case 0x9: return !c || z;
    case 0xA: return n == v;
    case 0xB: return n != v;
    case 0xC: return !z && n == v;
    case 0xD: return z || n != v;
    case 0xE: return true;
    default: return false;
    }
}

[[gnu::always_inline]] inline void Arm7::Exception(uint32_t vector, uint32_t mode, uint32_t returnAddress, bool disableFiq) {
    const uint32_t old = cpsr;
    SetMode(mode);
    Spsr() = old;
    r[14] = returnAddress;
    cpsr |= kI;
    if (disableFiq) {
        cpsr |= kF;
    }
    r[15] = vector;
}

// The value of a register as an operand: r15 reads as the instruction's address + 8
#define REG(n) ((n) == 15 ? r[15] + 4 : r[(n)])

[[gnu::always_inline]] inline uint32_t Arm7::Shifted(uint32_t op, bool &carry) {
    carry = cpsr & kC;
    if (op & (1u << 25)) {
        const uint32_t imm = op & 0xFF, rot = ((op >> 8) & 15) * 2;
        const uint32_t v = Ror(imm, rot);
        if (rot) {
            carry = v >> 31;
        }
        return v;
    }
    const unsigned rm = op & 15, type = (op >> 5) & 3;
    uint32_t v = REG(rm);
    unsigned amount;
    if (op & (1u << 4)) {
        // shift by a register (r15 as an operand then reads 12 ahead)
        if (rm == 15) {
            v += 4;
        }
        amount = r[(op >> 8) & 15] & 0xFF;
        cycles += 1;
        if (amount == 0) {
            return v;
        }
    } else {
        amount = (op >> 7) & 31;
        if (amount == 0) {
            switch (type) {
            case 0: return v; // LSL #0
            case 1: amount = 32; break;
            case 2: amount = 32; break;
            default: { // RRX
                const bool c = cpsr & kC;
                carry = v & 1;
                return (v >> 1) | (c ? 0x80000000u : 0);
            }
            }
        }
    }
    switch (type) {
    case 0: // LSL
        if (amount < 32) {
            carry = (v >> (32 - amount)) & 1;
            return v << amount;
        }
        carry = amount == 32 ? (v & 1) : false;
        return 0;
    case 1: // LSR
        if (amount < 32) {
            carry = (v >> (amount - 1)) & 1;
            return v >> amount;
        }
        carry = amount == 32 ? (v >> 31) : false;
        return 0;
    case 2: // ASR
        if (amount < 32) {
            carry = (v >> (amount - 1)) & 1;
            return static_cast<uint32_t>(static_cast<int32_t>(v) >> amount);
        }
        carry = v >> 31;
        return carry ? 0xFFFFFFFFu : 0;
    default: // ROR
        amount &= 31;
        if (amount == 0) {
            carry = v >> 31;
            return v;
        }
        carry = (v >> (amount - 1)) & 1;
        return Ror(v, amount);
    }
}

[[gnu::always_inline]] inline void Arm7::Execute(uint32_t op) {
    const uint32_t kind = (op >> 25) & 7;
    switch (kind) {
    case 0:
        if ((op & 0x0FC000F0u) == 0x00000090u) {
            // MUL, MLA
            const unsigned rd = (op >> 16) & 15, rn = (op >> 12) & 15, rs = (op >> 8) & 15, rm = op & 15;
            uint32_t v = r[rm] * r[rs];
            if (op & (1u << 21)) {
                v += r[rn];
            }
            r[rd] = v;
            if (op & (1u << 20)) {
                cpsr = (cpsr & ~(kN | kZ)) | (v & kN) | (v == 0 ? kZ : 0);
            }
            cycles += 2;
            return;
        }
        if ((op & 0x0F8000F0u) == 0x00800090u) {
            // UMULL, UMLAL, SMULL, SMLAL
            const unsigned hi = (op >> 16) & 15, lo = (op >> 12) & 15, rs = (op >> 8) & 15, rm = op & 15;
            uint64_t v = (op & (1u << 22)) ? static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(r[rm])) * static_cast<int32_t>(r[rs]))
                                           : static_cast<uint64_t>(r[rm]) * r[rs];
            if (op & (1u << 21)) {
                v += (static_cast<uint64_t>(r[hi]) << 32) | r[lo];
            }
            r[lo] = static_cast<uint32_t>(v);
            r[hi] = static_cast<uint32_t>(v >> 32);
            if (op & (1u << 20)) {
                cpsr = (cpsr & ~(kN | kZ)) | (r[hi] & kN) | (v == 0 ? kZ : 0);
            }
            cycles += 3;
            return;
        }
        if ((op & 0x0FB00FF0u) == 0x01000090u) {
            // SWP, SWPB
            const unsigned rn = (op >> 16) & 15, rd = (op >> 12) & 15, rm = op & 15;
            const uint32_t a = r[rn];
            if (op & (1u << 22)) {
                const uint8_t v = bus.Read8(a);
                bus.Write8(a, static_cast<uint8_t>(r[rm]));
                r[rd] = v;
            } else {
                const uint32_t v = ReadWordRotated(a);
                bus.Write32(a & ~3u, r[rm]);
                r[rd] = v;
            }
            cycles += 3;
            return;
        }
        if ((op & 0x0E000090u) == 0x00000090u && (op & 0x60)) {
            HalfTransfer(op);
            return;
        }
        if ((op & 0x0FBF0FFFu) == 0x010F0000u) {
            // MRS
            r[(op >> 12) & 15] = (op & (1u << 22)) ? Spsr() : cpsr;
            return;
        }
        if ((op & 0x0DB0F000u) == 0x0120F000u) {
        msr:
            // MSR (register or immediate)
            uint32_t v;
            if (op & (1u << 25)) {
                v = Ror(op & 0xFF, ((op >> 8) & 15) * 2);
            } else {
                v = r[op & 15];
            }
            uint32_t mask = 0;
            if (op & (1u << 19)) {
                mask |= 0xFF000000u;
            }
            if (op & (1u << 16)) {
                mask |= 0x000000FFu;
            }
            if (op & (1u << 22)) {
                uint32_t &s = Spsr();
                s = (s & ~mask) | (v & mask);
            } else {
                if ((cpsr & 0x1F) == kModeUsr) {
                    mask &= 0xFF000000u;
                }
                SetCpsr((cpsr & ~mask) | (v & mask));
            }
            return;
        }
        DataProcessing(op);
        return;
    case 1:
        if ((op & 0x0DB0F000u) == 0x0120F000u) {
            goto msr;
        }
        DataProcessing(op);
        return;
    case 2:
    case 3:
        if (kind == 3 && (op & 0x10)) {
            Exception(0x04, kModeUnd, r[15], false); // (undefined)
            return;
        }
        SingleTransfer(op);
        return;
    case 4:
        BlockTransfer(op);
        return;
    case 5: {
        // B, BL
        const int32_t offset = static_cast<int32_t>(op << 8) >> 6;
        if (op & (1u << 24)) {
            r[14] = r[15];
        }
        r[15] = r[15] + 4 + static_cast<uint32_t>(offset);
        cycles += 2;
        return;
    }
    case 7:
        if (op & (1u << 24)) {
            Exception(0x08, kModeSvc, r[15], false); // SWI
        }
        return; // (coprocessor instructions: nothing)
    default: return;
    }
}

[[gnu::always_inline]] inline void Arm7::DataProcessing(uint32_t op) {
    const unsigned opcode = (op >> 21) & 15, rn = (op >> 16) & 15, rd = (op >> 12) & 15;
    const bool s = op & (1u << 20);
    bool carry;
    const uint32_t b = Shifted(op, carry);
    uint32_t a = REG(rn);
    if (rn == 15 && !(op & (1u << 25)) && (op & (1u << 4))) {
        a += 4;
    }
    uint32_t result = 0;
    bool v = cpsr & kV;
    const uint32_t cin = (cpsr & kC) ? 1 : 0;
    auto add = [&](uint32_t x, uint32_t y, uint32_t c) {
        const uint64_t wide = static_cast<uint64_t>(x) + y + c;
        const uint32_t res = static_cast<uint32_t>(wide);
        carry = wide >> 32;
        v = ((~(x ^ y) & (x ^ res)) >> 31) & 1;
        return res;
    };
    auto sub = [&](uint32_t x, uint32_t y, uint32_t c) {
        // x - y - !c, carry = no borrow
        const uint64_t wide = static_cast<uint64_t>(x) + static_cast<uint32_t>(~y) + c;
        const uint32_t res = static_cast<uint32_t>(wide);
        carry = wide >> 32;
        v = (((x ^ y) & (x ^ res)) >> 31) & 1;
        return res;
    };
    bool write = true;
    switch (opcode) {
    case 0x0: result = a & b; break;
    case 0x1: result = a ^ b; break;
    case 0x2: result = sub(a, b, 1); break;
    case 0x3: result = sub(b, a, 1); break;
    case 0x4: result = add(a, b, 0); break;
    case 0x5: result = add(a, b, cin); break;
    case 0x6: result = sub(a, b, cin); break;
    case 0x7: result = sub(b, a, cin); break;
    case 0x8: result = a & b; write = false; break;
    case 0x9: result = a ^ b; write = false; break;
    case 0xA: result = sub(a, b, 1); write = false; break;
    case 0xB: result = add(a, b, 0); write = false; break;
    case 0xC: result = a | b; break;
    case 0xD: result = b; break;
    case 0xE: result = a & ~b; break;
    default: result = ~b; break;
    }
    if (write) {
        if (rd == 15) {
            r[15] = result;
            cycles += 2;
            if (s) {
                SetCpsr(Spsr()); // (return from an exception)
            }
            return;
        }
        r[rd] = result;
    }
    if (s) {
        cpsr = (cpsr & ~(kN | kZ | kC | kV)) | (result & kN) | (result == 0 ? kZ : 0) | (carry ? kC : 0) | (v ? kV : 0);
    }
}

[[gnu::always_inline]] inline uint32_t Arm7::ReadWordRotated(uint32_t a) {
    return Ror(bus.Read32(a & ~3u), (a & 3) * 8);
}

[[gnu::always_inline]] inline void Arm7::SingleTransfer(uint32_t op) {
    const unsigned rn = (op >> 16) & 15, rd = (op >> 12) & 15;
    const bool pre = op & (1u << 24), up = op & (1u << 23), byte = op & (1u << 22), wb = op & (1u << 21);
    const bool load = op & (1u << 20);
    uint32_t offset;
    if (op & (1u << 25)) {
        bool carry;
        offset = Shifted(op & ~(1u << 25) & ~0x10u, carry); // (a register shifted by an immediate)
    } else {
        offset = op & 0xFFF;
    }
    const uint32_t base = REG(rn);
    const uint32_t moved = up ? base + offset : base - offset;
    const uint32_t a = pre ? moved : base;
    cycles += 2;
    if (load) {
        const uint32_t v = byte ? bus.Read8(a) : ReadWordRotated(a);
        if (!pre || wb) {
            r[rn] = moved;
        }
        r[rd] = v;
    } else {
        const uint32_t v = rd == 15 ? r[15] + 8 : r[rd];
        if (byte) {
            bus.Write8(a, static_cast<uint8_t>(v));
        } else {
            bus.Write32(a & ~3u, v);
        }
        if (!pre || wb) {
            r[rn] = moved;
        }
    }
}

[[gnu::always_inline]] inline void Arm7::HalfTransfer(uint32_t op) {
    const unsigned rn = (op >> 16) & 15, rd = (op >> 12) & 15;
    const bool pre = op & (1u << 24), up = op & (1u << 23), wb = op & (1u << 21), load = op & (1u << 20);
    const uint32_t offset = (op & (1u << 22)) ? (((op >> 4) & 0xF0) | (op & 15)) : r[op & 15];
    const uint32_t base = REG(rn);
    const uint32_t moved = up ? base + offset : base - offset;
    const uint32_t a = pre ? moved : base;
    const unsigned sh = (op >> 5) & 3;
    cycles += 2;
    if (load) {
        uint32_t v;
        if (sh == 1) {
            v = bus.Read8(a & ~1u) | (bus.Read8((a & ~1u) + 1) << 8);
        } else if (sh == 2) {
            v = static_cast<uint32_t>(static_cast<int8_t>(bus.Read8(a)));
        } else {
            v = static_cast<uint32_t>(static_cast<int16_t>(bus.Read8(a & ~1u) | (bus.Read8((a & ~1u) + 1) << 8)));
        }
        if (!pre || wb) {
            r[rn] = moved;
        }
        r[rd] = v;
    } else {
        const uint32_t v = r[rd];
        bus.Write8(a & ~1u, static_cast<uint8_t>(v));
        bus.Write8((a & ~1u) + 1, static_cast<uint8_t>(v >> 8));
        if (!pre || wb) {
            r[rn] = moved;
        }
    }
}

[[gnu::always_inline]] inline void Arm7::BlockTransfer(uint32_t op) {
    const unsigned rn = (op >> 16) & 15;
    const bool pre = op & (1u << 24), up = op & (1u << 23), psr = op & (1u << 22), wb = op & (1u << 21);
    const bool load = op & (1u << 20);
    const uint32_t list = op & 0xFFFF;
    unsigned count = 0;
    for (int i = 0; i < 16; i++) {
        count += (list >> i) & 1;
    }
    const uint32_t base = r[rn];
    // Always from the lowest address up, whichever way the base moves
    uint32_t a = up ? base : base - count * 4;
    if (pre == up) {
        a += 4;
    }
    const uint32_t final = up ? base + count * 4 : base - count * 4;
    // With S and no PC (or a store): the user mode registers
    const bool userBank = psr && !(load && (list & 0x8000));
    const uint32_t mode = cpsr & 0x1F;
    if (userBank) {
        SetMode(kModeUsr);
    }
    if (wb && !load) {
        // (a stored base is the original when it is the first register)
    }
    for (int i = 0; i < 16; i++) {
        if (!(list & (1u << i))) {
            continue;
        }
        if (load) {
            r[i] = bus.Read32(a & ~3u);
        } else {
            bus.Write32(a & ~3u, i == 15 ? r[15] + 8 : r[i]);
        }
        a += 4;
    }
    if (userBank) {
        SetMode(mode);
    }
    if (wb && !(load && (list & (1u << rn)))) {
        r[rn] = final;
    }
    if (load && (list & 0x8000) && psr) {
        SetCpsr(Spsr());
    }
    cycles += count + 1;
}

#undef REG

// What a translated driver is made of (a friend of Arm7)
struct ArmCode {
    // The instruction at `pc`, made from `word`: false when it is not to run now, r15 left at it: the time is up, the
    // interrupt comes first, or sound RAM holds another word there (the interpreter does that one)
    [[gnu::always_inline]] static bool Next(Arm7 &c, uint32_t pc, uint32_t word) {
        uint32_t held;
        std::memcpy(&held, c.memory + pc, 4);
        if (c.cycles >= c.m_until || (c.m_fiq && !(c.cpsr & arm::kF)) || held != word) {
            c.r[15] = pc;
            return false;
        }
        c.r[15] = pc + 4;
        c.cycles += 1;
        c.translated++;
        return true;
    }
    // Before an instruction the C++ sound driver may take over at (translate_arm.py's STOPS): true when it is marked and
    // the bus has not been told of it yet, r15 left at it for Arm7::Run to do that
    [[gnu::always_inline]] static bool Stop(Arm7 &c, uint32_t pc) {
        if (c.hooks && c.hooks[pc >> 2] && c.m_hooked != pc) {
            c.r[15] = pc;
            return true;
        }
        c.m_hooked = ~0u;
        return false;
    }
    [[gnu::always_inline]] static bool If(const Arm7 &c, uint32_t cond) {
        return c.Condition(cond);
    }
    [[gnu::always_inline]] static void Do(Arm7 &c, uint32_t word) {
        c.Execute(word);
    }
};

} // namespace naomicomp
