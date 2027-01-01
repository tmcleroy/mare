// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The M37702's instructions (m37702.h): in a header for the programs that are translated to be made of them (../ops.h). `code` is where an
// instruction's bytes come from.
#pragma once

#include "m37702.h"

#include <algorithm>
#include <utility>

namespace mare {

// The cycles of the table for each way to an operand: read, written (STA)
//                                  imm  d dx dy (d) dxi diy  l  ly  a ax ay al alx  s siy
inline constexpr uint8_t kReads[16] = {2, 4, 5, 5, 6, 7, 8, 10, 11, 4, 6, 6, 6, 7, 5, 8};
inline constexpr uint8_t kWrites[16] = {0, 4, 5, 5, 7, 7, 7, 10, 11, 5, 5, 5, 6, 7, 5, 8};
// The way to the operand of an opcode's column, for the eight of Group
inline constexpr int8_t kColumn[32] = {-1, 5, -1, 14, -1, 1, -1, 7, -1, 0, -1, -1, -1, 9, -1, 12, -1, 6, 4, 15, -1, 2, -1, 8, -1, 11, -1, -1, -1, 10, -1, 13};

inline void M37702::SetPs(uint32_t v) {
    m_ps = static_cast<uint8_t>(v);
}

inline void M37702::Jump(uint32_t pc) {
    m_pc = pc & 0xFFFF;
    m_jumped = true;
}

inline void M37702::Branch(uint32_t offset) {
    const uint32_t to = (m_pg << 16 | m_pc) + offset;
    m_pg = to >> 16 & 0xFF;
    Jump(to);
}

// ASL, ROL, LSR, ROR, DEC and INC of a value
inline uint32_t M37702::Change(int what, uint32_t v, bool byte) {
    const uint32_t mask = byte ? 0xFF : 0xFFFF, top = byte ? 0x80 : 0x8000, carry = m_ps & kC;
    v &= mask;
    switch (what) {
    case 0: Carry(v & top); v = v << 1; break;
    case 1: Carry(v & top); v = v << 1 | carry; break;
    case 2: Carry(v & 1); v >>= 1; break;
    case 3: Carry(v & 1); v = v >> 1 | (carry ? top : 0); break;
    case 4: v--; break;
    default: v++; break;
    }
    Flags(v, byte);
    return v & mask;
}

template <class Code>
[[gnu::always_inline]] inline uint32_t M37702::Address(Code code, Mode mode) {
    const uint32_t x = Index(m_x), y = Index(m_y);
    if (mode >= kD && mode <= kDLIY && (m_dpr & 0xFF)) { // (a sum more)
        m_more++;
    }
    switch (mode) {
    case kD: return Direct(Fetch(code));
    case kDX: return Direct(Fetch(code) + x);
    case kDY: return Direct(Fetch(code) + y);
    case kDI: return m_dt + Read(Direct(Fetch(code)), false);
    case kDXI: return m_dt + Read(Direct(Fetch(code) + x), false);
    case kDIY: return m_dt + Read(Direct(Fetch(code)), false) + y;
    case kDLI:
    case kDLIY: {
        const uint32_t at = Direct(Fetch(code)), low = Read(at, false);
        return (low | Read(at + 2, true) << 16) + (mode == kDLIY ? y : 0);
    }
    case kA: return m_dt + Fetch16(code);
    case kAX: return m_dt + Fetch16(code) + x;
    case kAY: return m_dt + Fetch16(code) + y;
    case kL:
    case kLX: {
        const uint32_t low = Fetch16(code);
        return (low | static_cast<uint32_t>(Fetch(code)) << 16) + (mode == kLX ? x : 0);
    }
    case kS: return (m_s + Fetch(code)) & 0xFFFF;
    case kSIY: return m_dt + Read((m_s + Fetch(code)) & 0xFFFF, false) + y;
    default: return 0;
    }
}

// The eight that every column of the table has, with accumulator `a`
template <class Code>
[[gnu::always_inline]] inline int M37702::Group(Code code, int alu, Mode mode, uint32_t &a) {
    const bool byte = Byte();
    if (alu == kSta) {
        const uint32_t at = Address(code, mode);
        Write(at, a, byte);
        return kWrites[mode];
    }
    const uint32_t v = mode == kImm ? Immediate(code, byte) : Read(Address(code, mode), byte);
    switch (alu) {
    case kOra: Put(a, a | v, byte); Flags(a, byte); break;
    case kAnd: Put(a, a & v, byte); Flags(a, byte); break;
    case kEor: Put(a, a ^ v, byte); Flags(a, byte); break;
    case kAdc: Add(a, v, byte); break;
    case kLda: Put(a, v, byte); Flags(v, byte); break;
    case kCmp: {
        const uint32_t was = byte ? a & 0xFF : a;
        Carry(was >= v);
        Flags(was - v, byte);
        break;
    }
    default: Subtract(a, v, byte); break;
    }
    return kReads[mode];
}

template <class Code>
[[gnu::always_inline]] inline int M37702::Second(Code code, uint32_t &a) {
    const uint8_t byte1 = Fetch(code), op = Code::kFixed ? Code::Byte(1) : byte1; // (known already when it is compiled)
    const int column = kColumn[op & 31];
    if (column >= 0 && op != 0x89) {
        return 2 + Group(code, op >> 5, static_cast<Mode>(column), a);
    }
    const bool byte = Byte();
    switch (op) {
    case 0x0A: Put(a, Change(0, a, byte), byte); return 4;
    case 0x2A: Put(a, Change(1, a, byte), byte); return 4;
    case 0x4A: Put(a, Change(2, a, byte), byte); return 4;
    case 0x6A: Put(a, Change(3, a, byte), byte); return 4;
    case 0x1A: Put(a, Change(4, a, byte), byte); return 4;
    case 0x3A: Put(a, Change(5, a, byte), byte); return 4;
    case 0x1B: m_s = a; return 4;
    case 0x3B: Put(a, m_s, byte); Flags(a, byte); return 4;
    case 0x5B: m_dpr = a; return 4;
    case 0x7B: Put(a, m_dpr, byte); Flags(a, byte); return 4;
    case 0x48: byte ? Push8(a) : Push16(a); return 6;
    case 0x68: Put(a, byte ? Pull8() : Pull16(), byte); Flags(a, byte); return 7;
    case 0x8A: Put(a, Index(m_x), byte); Flags(a, byte); return 4;
    case 0x98: Put(a, Index(m_y), byte); Flags(a, byte); return 4;
    case 0xA8: Put(m_y, a, Short()); Flags(m_y, Short()); return 4;
    case 0xAA: Put(m_x, a, Short()); Flags(m_x, Short()); return 4;
    default:
        if (unknown) {
            unknown(Pc(), 0x4200 | op);
        }
        return 4;
    }
}

template <class Code>
[[gnu::always_inline]] inline int M37702::Third(Code code) {
    const uint8_t byte1 = Fetch(code), op = Code::kFixed ? Code::Byte(1) : byte1; // (known already when it is compiled)
    const int column = kColumn[op & 31];
    const bool byte = Byte();
    if (column >= 0 && op < 0x40) {
        const Mode mode = static_cast<Mode>(column);
        const uint32_t v = mode == kImm ? Immediate(code, byte) : Read(Address(code, mode), byte), mask = byte ? 0xFF : 0xFFFF;
        const int bits = byte ? 8 : 16;
        if (op < 0x20) { // MPY
            const uint32_t product = (m_a & mask) * v;
            Put(m_a, product, byte);
            Put(m_b, product >> bits, byte);
            m_ps = static_cast<uint8_t>((m_ps & ~(kC | kZ | kN)) | (product ? 0 : kZ) | (product >> (2 * bits - 1) & 1 ? kN : 0));
            return 14 + kReads[mode] + (byte ? 0 : 8);
        }
        if (!v) {
            return kReads[mode] + 17 + Software(0xFFFC);
        }
        const uint32_t whole = (m_b & mask) << bits | (m_a & mask), quotient = whole / v;
        const bool over = quotient > mask;
        m_ps = static_cast<uint8_t>((m_ps & ~(kC | kV)) | (over ? kC | kV : 0));
        Put(m_a, quotient, byte);
        Put(m_b, whole % v, byte);
        Flags(quotient, byte);
        return 25 + kReads[mode] + (byte ? 0 : 16);
    }
    switch (op) {
    case 0x28: std::swap(m_a, m_b); // (both halves of both, when they are 8 bits as well: not said)
        if (byte) {
            const uint32_t high = m_a & 0xFF00;
            m_a = (m_b & 0xFF00) | (m_a & 0xFF);
            m_b = high | (m_b & 0xFF);
        }
        Flags(m_a, byte);
        return 6;
    case 0x49: { // RLA
        const uint32_t by = Immediate(code, byte), bits = byte ? 8 : 16, v = byte ? m_a & 0xFF : m_a, n = by % bits;
        Put(m_a, v << n | v >> (bits - n), byte);
        return 6 + static_cast<int>(by);
    }
    case 0xC2: m_dt = static_cast<uint32_t>(Fetch(code)) << 16; return 5;
    default:
        if (unknown) {
            unknown(Pc(), 0x8900 | op);
        }
        return 4;
    }
}

template <class Code>
[[gnu::always_inline]] inline int M37702::Step(Code code) {
    const uint8_t byte0 = Fetch(code), op = Code::kFixed ? Code::Byte(0) : byte0; // (known already when it is compiled)
    if (op == 0x42) {
        return Second(code, m_b);
    }
    if (op == 0x89) {
        return Third(code);
    }
    const int column = kColumn[op & 31];
    if (column >= 0) {
        return Group(code, op >> 5, static_cast<Mode>(column), m_a);
    }
    const bool byte = Byte(), narrow = Short();
    auto branch = [this, code](bool taken) {
        const uint32_t to = static_cast<uint32_t>(static_cast<int8_t>(Fetch(code)));
        if (taken) {
            Branch(to);
        }
        return taken ? 6 : 4;
    };
    auto change = [this, code, byte](int what, Mode mode) { // (in memory)
        const uint32_t at = Address(code, mode), v = Read(at, byte);
        Write(at, Change(what, v, byte), byte);
        return mode == kAX ? 8 : 7;
    };
    auto load = [this, code, narrow](uint32_t &r, Mode mode) {
        const uint32_t v = mode == kImm ? Immediate(code, narrow) : Read(Address(code, mode), narrow);
        Put(r, v, narrow);
        Flags(v, narrow);
        return static_cast<int>(kReads[mode]);
    };
    auto store = [this, code, narrow](uint32_t r, Mode mode) {
        const uint32_t at = Address(code, mode);
        Write(at, r, narrow);
        return static_cast<int>(kWrites[mode]);
    };
    auto compare = [this, code, narrow](uint32_t r, Mode mode) {
        const uint32_t v = mode == kImm ? Immediate(code, narrow) : Read(Address(code, mode), narrow), was = Index(r);
        Carry(was >= v);
        Flags(was - v, narrow);
        return static_cast<int>(kReads[mode]);
    };
    auto put = [this](uint32_t &r, uint32_t v, bool small) {
        Put(r, v, small);
        Flags(v, small);
        return 2;
    };
    auto immediateTo = [this, code, byte](Mode mode) { // LDM
        const uint32_t at = Address(code, mode), v = Immediate(code, byte);
        Write(at, v, byte);
        return mode == kD ? 4 : mode == kAX ? 6 : 5;
    };
    auto bits = [this, code, byte](Mode mode, bool set) { // SEB, CLB
        const uint32_t at = Address(code, mode), v = Read(at, byte), mask = Immediate(code, byte);
        Write(at, set ? v | mask : v & ~mask, byte);
        return mode == kD ? 8 : 9;
    };
    auto test = [this, code, byte](Mode mode, bool set) { // BBS, BBC
        const uint32_t v = Read(Address(code, mode), byte), mask = Immediate(code, byte);
        const uint32_t to = static_cast<uint32_t>(static_cast<int8_t>(Fetch(code)));
        const bool taken = set ? (v & mask) == mask : !(v & mask);
        if (taken) {
            Branch(to);
        }
        return (mode == kD ? 7 : 8) + (taken ? 2 : 0);
    };
    auto move = [this, code, narrow, byte](int by) { // MVN, MVP: two bytes at a time, and an interrupt can come between
        const uint32_t to = static_cast<uint32_t>(Fetch(code)) << 16, from = static_cast<uint32_t>(Fetch(code)) << 16;
        m_dt = to;
        uint32_t left = byte ? m_a & 0xFF : m_a;
        if (!left) {
            Put(m_a, 0xFFFF, byte);
            return by > 0 ? 7 : 9;
        }
        const int n = left > 1 ? 2 : 1;
        for (int i = 0; i < n; i++) {
            Write(to | Index(m_y), Read(from | Index(m_x), true), true);
            Put(m_x, m_x + static_cast<uint32_t>(by), narrow);
            Put(m_y, m_y + static_cast<uint32_t>(by), narrow);
            left--;
        }
        m_data = m_more = 0; // (all in the table's)
        Put(m_a, left ? left : 0xFFFF, byte);
        if (left) {
            m_pc = (m_pc - 3) & 0xFFFF;
            m_bytes = 0;
            return 7;
        }
        return (n == 2 ? 7 : 4) + (by > 0 ? 7 : 9) + (n == 1 && by < 0 ? 1 : 0);
    };
    switch (op) {
    case 0x00: Fetch(code); return 2 + Software(0xFFFA);
    case 0x02: Fetch(code); return 2;
    case 0x04: return bits(kD, true);
    case 0x0C: return bits(kA, true);
    case 0x14: return bits(kD, false);
    case 0x1C: return bits(kA, false);
    case 0x24: return test(kD, true);
    case 0x2C: return test(kA, true);
    case 0x34: return test(kD, false);
    case 0x3C: return test(kA, false);
    case 0x06: return change(0, kD);
    case 0x0E: return change(0, kA);
    case 0x16: return change(0, kDX);
    case 0x1E: return change(0, kAX);
    case 0x26: return change(1, kD);
    case 0x2E: return change(1, kA);
    case 0x36: return change(1, kDX);
    case 0x3E: return change(1, kAX);
    case 0x46: return change(2, kD);
    case 0x4E: return change(2, kA);
    case 0x56: return change(2, kDX);
    case 0x5E: return change(2, kAX);
    case 0x66: return change(3, kD);
    case 0x6E: return change(3, kA);
    case 0x76: return change(3, kDX);
    case 0x7E: return change(3, kAX);
    case 0xC6: return change(4, kD);
    case 0xCE: return change(4, kA);
    case 0xD6: return change(4, kDX);
    case 0xDE: return change(4, kAX);
    case 0xE6: return change(5, kD);
    case 0xEE: return change(5, kA);
    case 0xF6: return change(5, kDX);
    case 0xFE: return change(5, kAX);
    case 0x0A: Put(m_a, Change(0, m_a, byte), byte); return 2;
    case 0x2A: Put(m_a, Change(1, m_a, byte), byte); return 2;
    case 0x4A: Put(m_a, Change(2, m_a, byte), byte); return 2;
    case 0x6A: Put(m_a, Change(3, m_a, byte), byte); return 2;
    case 0x1A: Put(m_a, Change(4, m_a, byte), byte); return 2;
    case 0x3A: Put(m_a, Change(5, m_a, byte), byte); return 2;
    case 0xCA: Put(m_x, Change(4, m_x, narrow), narrow); return 2;
    case 0x88: Put(m_y, Change(4, m_y, narrow), narrow); return 2;
    case 0xE8: Put(m_x, Change(5, m_x, narrow), narrow); return 2;
    case 0xC8: Put(m_y, Change(5, m_y, narrow), narrow); return 2;
    case 0x10: return branch(!(m_ps & kN));
    case 0x30: return branch(m_ps & kN);
    case 0x50: return branch(!(m_ps & kV));
    case 0x70: return branch(m_ps & kV);
    case 0x90: return branch(!(m_ps & kC));
    case 0xB0: return branch(m_ps & kC);
    case 0xD0: return branch(!(m_ps & kZ));
    case 0xF0: return branch(m_ps & kZ);
    case 0x80: Branch(static_cast<uint32_t>(static_cast<int8_t>(Fetch(code)))); return 4;
    case 0x82: Branch(static_cast<uint32_t>(static_cast<int16_t>(Fetch16(code)))); return 4;
    case 0x4C: Jump(Fetch16(code)); return 2;
    case 0x5C: {
        const uint32_t to = Fetch16(code);
        m_pg = Fetch(code);
        Jump(to);
        return 4;
    }
    case 0x6C: Jump(Read(Fetch16(code), false)); return 4;
    case 0x7C: Jump(Read(m_pg << 16 | ((Fetch16(code) + Index(m_x)) & 0xFFFF), false)); return 6;
    case 0xDC: {
        const uint32_t at = Fetch16(code), to = Read(at, false);
        m_pg = Read(at + 2, true);
        Jump(to);
        return 8;
    }
    case 0x20: {
        const uint32_t to = Fetch16(code);
        Push16(m_pc);
        Jump(to);
        return 6;
    }
    case 0x22: {
        const uint32_t to = Fetch16(code), bank = Fetch(code);
        Push8(m_pg);
        Push16(m_pc);
        m_pg = bank;
        Jump(to);
        return 8;
    }
    case 0xFC: {
        const uint32_t to = Read(m_pg << 16 | ((Fetch16(code) + Index(m_x)) & 0xFFFF), false);
        Push16(m_pc);
        Jump(to);
        return 8;
    }
    case 0x60: Jump(Pull16()); return 5;
    case 0x6B: {
        const uint32_t to = Pull16();
        m_pg = Pull8();
        Jump(to);
        return 8;
    }
    case 0x40: {
        const uint32_t ps = Pull16(), to = Pull16();
        SetPs(ps);
        m_ipl = ps >> 8 & 7;
        m_pg = Pull8();
        Jump(to);
        return 11;
    }
    case 0x08: Push16(static_cast<uint32_t>(m_ipl) << 8 | m_ps); return 4;
    case 0x28: {
        const uint32_t ps = Pull16();
        SetPs(ps);
        m_ipl = ps >> 8 & 7;
        return 6;
    }
    case 0x18: m_ps &= static_cast<uint8_t>(~kC); return 2;
    case 0x38: m_ps |= kC; return 2;
    case 0x58: m_ps &= static_cast<uint8_t>(~kI); return 2;
    case 0x78: m_ps |= kI; return 2;
    case 0xB8: m_ps &= static_cast<uint8_t>(~kV); return 2;
    case 0xD8: m_ps &= static_cast<uint8_t>(~kM); return 2;
    case 0xF8: m_ps |= kM; return 2;
    case 0xC2: SetPs(m_ps & ~static_cast<uint32_t>(Fetch(code))); return 4;
    case 0xE2: SetPs(m_ps | static_cast<uint32_t>(Fetch(code))); return 3;
    case 0x48: byte ? Push8(m_a) : Push16(m_a); return 4;
    case 0xDA: narrow ? Push8(m_x) : Push16(m_x); return 4;
    case 0x5A: narrow ? Push8(m_y) : Push16(m_y); return 4;
    case 0x0B: Push16(m_dpr); return 4;
    case 0x4B: Push8(m_pg); return 3;
    case 0x8B: Push8(m_dt >> 16); return 3;
    case 0x68: put(m_a, byte ? Pull8() : Pull16(), byte); return 5;
    case 0xFA: put(m_x, narrow ? Pull8() : Pull16(), narrow); return 5;
    case 0x7A: put(m_y, narrow ? Pull8() : Pull16(), narrow); return 5;
    case 0x2B: m_dpr = Pull16(); return 5;
    case 0xAB: {
        const uint32_t v = Pull8();
        m_dt = v << 16;
        Flags(v, true);
        return 6;
    }
    case 0xF4: Push16(Fetch16(code)); return 5;
    case 0xD4: {
        const uint32_t at = Address(code, kD);
        Push16(Read(at, false));
        return 5;
    }
    case 0x62: {
        const uint32_t v = Fetch16(code);
        Push16(m_pc + v);
        return 5;
    }
    case 0xEB: { // PSH
        const uint8_t which = Fetch(code);
        int more = 0;
        if (which & 1) { byte ? Push8(m_a) : Push16(m_a); more += 2; }
        if (which & 2) { byte ? Push8(m_b) : Push16(m_b); more += 2; }
        if (which & 4) { narrow ? Push8(m_x) : Push16(m_x); more += 2; }
        if (which & 8) { narrow ? Push8(m_y) : Push16(m_y); more += 2; }
        if (which & 0x10) { Push16(m_dpr); more += 2; }
        if (which & 0x20) { Push8(m_dt >> 16); more += 1; }
        if (which & 0x40) { Push8(m_pg); more += 1; }
        if (which & 0x80) { Push16(static_cast<uint32_t>(m_ipl) << 8 | m_ps); more += 2; }
        return 12 + more;
    }
    case 0xFB: { // PUL
        const uint8_t which = Fetch(code);
        int more = 0;
        if (which & 0x80) {
            const uint32_t ps = Pull16();
            SetPs(ps);
            m_ipl = ps >> 8 & 7;
            more += 3;
        }
        if (which & 0x20) { m_dt = Pull8() << 16; more += 3; }
        if (which & 0x10) { m_dpr = Pull16(); more += 4; }
        if (which & 8) { Put(m_y, Short() ? Pull8() : Pull16(), Short()); more += 3; }
        if (which & 4) { Put(m_x, Short() ? Pull8() : Pull16(), Short()); more += 3; }
        if (which & 2) { Put(m_b, Byte() ? Pull8() : Pull16(), Byte()); more += 3; }
        if (which & 1) { Put(m_a, Byte() ? Pull8() : Pull16(), Byte()); more += 3; }
        return 14 + more;
    }
    case 0x44: return move(-1);
    case 0x54: return move(1);
    case 0x1B: m_s = m_a; return 2;
    case 0x3B: return put(m_a, m_s, byte);
    case 0x5B: m_dpr = m_a; return 2;
    case 0x7B: return put(m_a, m_dpr, byte);
    case 0x8A: return put(m_a, Index(m_x), byte);
    case 0x98: return put(m_a, Index(m_y), byte);
    case 0xA8: return put(m_y, m_a, narrow);
    case 0xAA: return put(m_x, m_a, narrow);
    case 0x9A: m_s = Index(m_x); return 2;
    case 0xBA: return put(m_x, m_s, narrow);
    case 0x9B: return put(m_y, m_x, narrow);
    case 0xBB: return put(m_x, m_y, narrow);
    case 0x64: return immediateTo(kD);
    case 0x74: return immediateTo(kDX);
    case 0x9C: return immediateTo(kA);
    case 0x9E: return immediateTo(kAX);
    case 0x84: return store(m_y, kD);
    case 0x8C: return store(m_y, kA);
    case 0x94: return store(m_y, kDX);
    case 0x86: return store(m_x, kD);
    case 0x8E: return store(m_x, kA);
    case 0x96: return store(m_x, kDY);
    case 0xA0: return load(m_y, kImm);
    case 0xA4: return load(m_y, kD);
    case 0xAC: return load(m_y, kA);
    case 0xB4: return load(m_y, kDX);
    case 0xBC: return load(m_y, kAX);
    case 0xA2: return load(m_x, kImm);
    case 0xA6: return load(m_x, kD);
    case 0xAE: return load(m_x, kA);
    case 0xB6: return load(m_x, kDY);
    case 0xBE: return load(m_x, kAY);
    case 0xC0: return compare(m_y, kImm);
    case 0xC4: return compare(m_y, kD);
    case 0xCC: return compare(m_y, kA);
    case 0xE0: return compare(m_x, kImm);
    case 0xE4: return compare(m_x, kD);
    case 0xEC: return compare(m_x, kA);
    case 0xCB: m_waiting = true; return 3;
    case 0xDB: m_stopped = true; return 3;
    case 0xEA: return 2;
    default:
        if (unknown) {
            unknown(Pc(), op);
        }
        return 2;
    }
}

// One instruction, with what the bus unit's queue makes of its time
template <class Code>
[[gnu::always_inline]] inline void M37702::One(Code code) {
    const uint32_t pc = m_pc, pg = m_pg;
    const int read = pg == 0 && pc >= 0xC000 ? 2 : m_registers[0x5E] & 4 ? 2 : 3; // (of the queue's bytes)
    m_bytes = m_data = m_more = 0;
    m_jumped = false;
    int time = Step(code);
    // The queue: the bus reads it full while the instruction does not need it, and the instruction waits when it is empty
    int idle = time + m_more - m_data + m_idle;
    uint32_t next = pc + static_cast<uint32_t>(m_queue);
    auto fill = [&] {
        const int got = next & 1 ? 1 : 2;
        next += static_cast<uint32_t>(got);
        m_queue += got;
    };
    time += m_more;
    if (m_queue < 1 && m_bytes) {
        time += std::max(0, read - 1 - m_idle);
        idle -= 1 + m_idle;
        fill();
    }
    while (m_queue < m_bytes) {
        if (idle < read) {
            time += read - std::max(idle, 0);
            idle = read;
        }
        idle -= read;
        fill();
    }
    m_queue -= m_bytes;
    if (m_jumped) {
        m_queue = m_idle = 0;
    } else {
        idle = std::max(idle, 0);
        while (m_queue <= 1 && idle >= read) {
            idle -= read;
            fill();
        }
        m_idle = m_queue <= 1 ? idle : 0;
    }
    cycles += static_cast<uint64_t>(time);
}

} // namespace mare
