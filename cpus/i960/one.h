// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// One instruction of the i960 (i960.h). Its words are constants in translated code, and then only one case is left of all this.
#pragma once

#include "i960.h"

#include <bit>
#include <cmath>

namespace mare {

template <unsigned N> inline void I960::LoadMany(uint32_t a, uint32_t to) {
    if (a < kPages << 16 && !(a & 3) && (a & 0xFFFF) <= 0x10000 - N * 4) [[likely]] {
        if (const uint8_t *p = readPage[a >> 16]) [[likely]] {
            uint32_t v[N];
            memcpy(v, p + (a & 0xFFFF), sizeof v);
            for (unsigned i = 0; i < N; i++) {
                r[(to + i) & 31] = v[i];
            }
            return;
        }
    }
    ManySlow(a, to, N, false);
}
template <unsigned N> inline void I960::StoreMany(uint32_t a, uint32_t from) {
    if (a < kPages << 16 && !(a & 3) && (a & 0xFFFF) <= 0x10000 - N * 4) [[likely]] {
        if (uint8_t *p = writePage[a >> 16]) [[likely]] {
            uint32_t v[N];
            for (unsigned i = 0; i < N; i++) {
                v[i] = r[(from + i) & 31];
            }
            memcpy(p + (a & 0xFFFF), v, sizeof v);
            return;
        }
    }
    ManySlow(a, from, N, true);
}

// ---- Time ----

// The registers an instruction reads or writes: while a load of one of them is on its way, it waits
constexpr uint32_t I960::Uses(uint32_t op) {
    const uint32_t kind = op >> 24, reg = op >> 19 & 31, base = op >> 14 & 31;
    if (kind < 0x20) {
        return kind == 0x09 || kind == 0x0A ? ~0u : kind == 0x0B ? 1u << 30 : 0;
    }
    if (kind < 0x40) {
        return kind < 0x28 ? 1u << reg : (op & 0x2000 ? 0 : 1u << reg) | 1u << base;
    }
    if (kind < 0x80) {
        const uint32_t sub = op >> 7 & 15;
        const unsigned n = kind >= 0x5C && kind < 0x60 ? kind - 0x5B : kind == 0x69 || kind == 0x6D || kind == 0x79 || kind == 0x6E ? 2 : 1;
        const unsigned to = kind == 0x67 || (kind == 0x6C && (sub == 1 || sub == 3)) ? 2 : n;
        uint32_t v = (op & 0x800 ? 0 : Group(op & 31, n)) | (op & 0x1000 || (kind >= 0x5C && kind < 0x60) ? 0 : Group(base, kind == 0x67 && sub == 1 ? 2 : n));
        if (!(kind >= 0x67 && op & 0x2000)) {
            v |= Group(reg, to);
        }
        return v;
    }
    const uint32_t mode = op >> 10 & 15;
    uint32_t v = 0;
    if (!(op & 0x1000)) {
        v = op & 0x2000 ? 1u << base : 0;
    } else {
        v = (mode == 4 || mode == 7 || mode == 13 || mode == 15 ? 1u << base : 0) | (mode == 7 || mode == 14 || mode == 15 ? 1u << (op & 31) : 0);
    }
    if (kind == 0x86) {
        return ~0u;
    }
    if (kind == 0x84) {
        return v;
    }
    return v | Group(reg, kind == 0x98 || kind == 0x9A ? 2 : kind == 0xA0 || kind == 0xA2 ? 3 : kind == 0xB0 || kind == 0xB2 ? 4 : 1);
}
constexpr uint32_t I960::Leaves(uint32_t op) {
    const uint32_t kind = op >> 24, sub = op >> 7 & 15, to = op >> 19 & 31;
    if (IsStore(kind)) {
        return kNoResult | kStored;
    }
    if (kind == 0x58) {
        return to;
    }
    if (kind == 0x59 || kind == 0x5C || kind == 0x70 || kind == 0x74) {
        return to;
    }
    if (kind == 0x5A) {
        return kSetsCondition | (sub >= 4 && sub < 8 ? to : static_cast<uint32_t>(kNoResult));
    }
    if (kind == 0x5B || (kind == 0x64 && sub < 2)) {
        return kSetsCondition | to;
    }
    return kNoResult | ((kind == 0x68 || kind == 0x69) && sub == 5 ? static_cast<uint32_t>(kSetsCondition) : 0);
}
inline void I960::Fetched(uint32_t at) {
    if (at >> 4 != m_inLine || cycles < m_lineDone) [[unlikely]] {
        FetchSlow(at);
    }
}

inline void I960::One(uint32_t at, uint32_t op, uint32_t extra) {
    const uint32_t reg = op >> 19 & 31, sub = op >> 7 & 15, last = m_last;
    // (a branch is seen to while the instruction before it is still at work: `over` cycles of it cost nothing)
    const uint64_t came = cycles, over = cycles - m_began - (cycles != m_began);
    Fetched(at);
    if (HasExtra(op) && (at & 15) == 12) {
        Fetched(at + 4);
    }
    const uint32_t free = cycles == came ? static_cast<uint32_t>(std::min<uint64_t>(over, 8)) : 0;
    if (m_pending & Uses(op)) [[unlikely]] {
        WaitFor(Uses(op));
    }
    if (last & kStored && op >> 31 == 0) {
        cycles++;
    }
    m_began = cycles;
    m_last = Leaves(op);
    // One cycle more when neither operand is a literal and the second is not what the last instruction made
    const uint32_t two = !(op & 0x1800) && (last & 63) != (op >> 14 & 31);
    const uint32_t late = last >> 6 & 1; // (the condition was set just now)
    const auto branch = [&](uint32_t time, uint32_t least) { cycles += std::max(least + free, time) - free; };
    switch (op >> 24) {
    case 0x08: branch(2, 0); ip += Far(op); return;                     // b
    case 0x09: Call(ip + Far(op), 0, r[SP]); return;                    // call
    case 0x0A: Return(); return;                                        // ret
    case 0x0B: branch(4, 2); r[G14] = ip; ip += Far(op); return;         // bal
    case 0x10: case 0x11: case 0x12: case 0x13: case 0x14: case 0x15: case 0x16: case 0x17: // b<condition>
        if (Holds(op >> 24 & 7)) {
            branch(2 + late, 0);
            ip = (ip + Far(op)) & ~3u;
        } else {
            branch(1 + late, 0);
        }
        return;
    case 0x18: case 0x19: case 0x1A: case 0x1B: case 0x1C: case 0x1D: case 0x1E: case 0x1F: // fault<condition>
        cycles += 1;
        if (Holds(op >> 24 & 7)) {
            Unknown(op);
        }
        return;
    case 0x20: case 0x21: case 0x22: case 0x23: case 0x24: case 0x25: case 0x26: case 0x27: // test<condition>
        branch(2 + late, 0);
        r[reg] = Holds(op >> 24 & 7);
        return;
    case 0x30: case 0x37: { // bbc, bbs
        const uint32_t bit = (op & 0x2000 ? reg : r[reg]) & 31;
        const bool set = r[op >> 14 & 31] >> bit & 1;
        if (set == ((op >> 24) == 0x37)) {
            Condition(2);
            branch(5, 3);
            ip = (ip + Near(op)) & ~3u;
        } else {
            branch(4, 3);
            Condition(0);
        }
        return;
    }
    case 0x31: case 0x32: case 0x33: case 0x34: case 0x35: case 0x36: // cmpob<condition>
        CompareO(op & 0x2000 ? reg : r[reg], r[op >> 14 & 31]);
        if (ac & (op >> 24 & 7)) {
            branch(5, 3);
            ip = (ip + Near(op)) & ~3u;
        } else {
            branch(4, 3);
        }
        return;
    case 0x39: case 0x3A: case 0x3B: case 0x3C: case 0x3D: case 0x3E: // cmpib<condition>
        CompareI(op & 0x2000 ? reg : r[reg], r[op >> 14 & 31]);
        if (ac & (op >> 24 & 7)) {
            branch(5, 3);
            ip = (ip + Near(op)) & ~3u;
        } else {
            branch(4, 3);
        }
        return;

    case 0x58: {
        const uint32_t a = Src1(op), b = Src2(op), bit = 1u << (a & 31);
        cycles += (sub == 0 || sub == 3 || sub == 15 || sub == 12 ? 2 : 1) + (sub == 10 ? 0 : two);
        switch (sub) {
        case 0: Dst(op) = b ^ bit; return;    // notbit
        case 1: Dst(op) = b & a; return;      // and
        case 2: Dst(op) = b & ~a; return;     // andnot
        case 3: Dst(op) = b | bit; return;    // setbit
        case 4: Dst(op) = ~b & a; return;     // notand
        case 6: Dst(op) = b ^ a; return;      // xor
        case 7: Dst(op) = b | a; return;      // or
        case 8: Dst(op) = ~b & ~a; return;    // nor
        case 9: Dst(op) = ~(b ^ a); return;   // xnor
        case 10: Dst(op) = ~a; return;        // not
        case 11: Dst(op) = b | ~a; return;    // ornot
        case 12: Dst(op) = b & ~bit; return;  // clrbit
        case 13: Dst(op) = ~b | a; return;    // notor
        case 14: Dst(op) = ~b | ~a; return;   // nand
        case 15: Dst(op) = ac & 2 ? b | bit : b & ~bit; return; // alterbit
        default: Unknown(op); return;
        }
    }
    case 0x59: {
        const uint32_t a = Src1(op), b = Src2(op);
        const int32_t s = static_cast<int32_t>(b);
        cycles += (sub == 10 || sub == 11 || sub == 14 ? 2 : 1) + two;
        switch (sub) {
        case 0: case 1: Dst(op) = b + a; return; // addo, addi
        case 2: case 3: Dst(op) = b - a; return; // subo, subi
        case 8: Dst(op) = a >= 32 ? 0 : b >> a; return; // shro
        case 10: // shrdi: towards zero
            Dst(op) = a >= 32 ? 0 : static_cast<uint32_t>((s >> a) + (s < 0 && (b & ((1u << a) - 1)) ? 1 : 0));
            return;
        case 11: Dst(op) = static_cast<uint32_t>(s >> (a >= 32 ? 31 : a)); return; // shri
        case 12: case 14: Dst(op) = a >= 32 ? 0 : b << a; return;                  // shlo, shli
        case 13: Dst(op) = std::rotl(b, static_cast<int>(a & 31)); return;         // rotate
        default: Unknown(op); return;
        }
    }
    case 0x5A: {
        const uint32_t a = Src1(op), b = Src2(op);
        cycles += sub == 2 || sub == 3 ? 1 + late : (sub < 4 ? 1 : 2) + two;
        switch (sub) {
        case 0: CompareO(a, b); return; // cmpo
        case 1: CompareI(a, b); return; // cmpi
        case 2:                         // concmpo
            if (!(ac & 4)) {
                Condition(a <= b ? 2 : 1);
            }
            return;
        case 3: // concmpi
            if (!(ac & 4)) {
                Condition(static_cast<int32_t>(a) <= static_cast<int32_t>(b) ? 2 : 1);
            }
            return;
        case 4: CompareO(a, b); Dst(op) = b + 1; return; // cmpinco
        case 5: CompareI(a, b); Dst(op) = b + 1; return; // cmpinci
        case 6: CompareO(a, b); Dst(op) = b - 1; return; // cmpdeco
        case 7: CompareI(a, b); Dst(op) = b - 1; return; // cmpdeci
        case 12: {                                       // scanbyte
            const uint32_t x = a ^ b;
            Condition(!(x & 0xFF) || !(x & 0xFF00) || !(x & 0xFF0000) || !(x & 0xFF000000) ? 2 : 0);
            return;
        }
        case 14: Condition(b >> (a & 31) & 1 ? 2 : 0); return; // chkbit
        default: Unknown(op); return;
        }
    }
    case 0x5B: {
        const uint32_t a = Src1(op), b = Src2(op);
        cycles += 1 + late;
        if (sub != 0 && sub != 2) {
            Unknown(op);
            return;
        }
        const uint32_t x = sub ? ~a : a; // addc; subc: the other way up, the carry being "no borrow"
        const uint64_t sum = static_cast<uint64_t>(b) + x + (ac >> 1 & 1);
        const uint32_t v = static_cast<uint32_t>(sum);
        Condition(static_cast<uint32_t>(sum >> 32) << 1 | ((v ^ x) & (v ^ b)) >> 31);
        Dst(op) = v;
        return;
    }
    case 0x5C: case 0x5D: case 0x5E: case 0x5F: { // mov, movl, movt, movq
        if (sub != 12) {
            Unknown(op);
            return;
        }
        const unsigned n = (op >> 24 & 3) + 1;
        cycles += n;
        const uint32_t to = n == 1 ? reg : n == 2 ? reg & 30 : reg & 28, from = op & 31;
        uint32_t v[4] = {from, from, from, from};
        if (!(op & 0x800)) {
            for (unsigned i = 0; i < n; i++) {
                v[i] = r[(from + i) & 31];
            }
        }
        for (unsigned i = 0; i < n; i++) {
            r[to + i] = v[i];
        }
        return;
    }
    case 0x64:
        if (sub <= 1) { // spanbit, scanbit
            cycles += 11;
            const uint32_t a = sub ? Src1(op) : ~Src1(op);
            Condition(a ? 2 : 0);
            Dst(op) = a ? 31u - static_cast<uint32_t>(std::countl_zero(a)) : ~0u;
            return;
        }
        Rare(op);
        return;
    case 0x67:
        if (sub == 0) { // emul
            cycles += 24;
            Set64(op, static_cast<uint64_t>(Src1(op)) * Src2(op));
            return;
        }
        if (sub == 4) { // cvtir
            cycles += 43;
            SetF(op, static_cast<int32_t>(Src1(op)));
            return;
        }
        Rare(op);
        return;
    case 0x68:
        if (sub == 5) { // cmpr
            cycles += 10;
            CompareF(Src1F(op), Src2F(op));
            return;
        }
        if (sub == 8) { // sqrtr
            cycles += 104;
            SetF(op, std::sqrt(Src1F(op)));
            return;
        }
        Rare(op);
        return;
    case 0x69:
        if (sub == 5) { // cmprl
            cycles += 12;
            CompareF(Src1L(op), Src2L(op));
            return;
        }
        Rare(op);
        return;
    case 0x6C:
        if (sub == 0) { // cvtri
            cycles += 33;
            Dst(op) = ToInt32(RoundToInt(Src1F(op)));
            return;
        }
        if (sub == 2) { // cvtzri
            cycles += 43;
            Dst(op) = ToInt32(Src1F(op));
            return;
        }
        if (sub == 9) { // movr
            cycles += 5;
            if (!(op & 0x2800)) {
                Dst(op) = r[op & 31];
            } else {
                SetF(op, Src1F(op));
            }
            return;
        }
        Rare(op);
        return;
    case 0x6D:
        if (sub == 9) { // movrl
            cycles += 6;
            SetL(op, Src1L(op));
            return;
        }
        Unknown(op);
        return;
    case 0x70: case 0x74: {
        const uint32_t a = Src1(op), b = Src2(op);
        const bool sign = (op >> 24) == 0x74;
        if (sub == 1) { // mulo, muli
            cycles += MultiplyTime(a);
            Dst(op) = a * b;
            return;
        }
        cycles += 37;
        if (sub != 8 && sub != 11 && !(sign && sub == 9)) {
            Unknown(op);
            return;
        }
        if (!a || (sign && b == 0x80000000 && a == ~0u)) { // (by nothing it is a fault there, which no game seen makes)
            Dst(op) = sub == 11 ? (a ? b : 0) : (a ? 0 : b);
            return;
        }
        if (!sign) {
            Dst(op) = sub == 11 ? b / a : b % a; // divo, remo
            return;
        }
        const int32_t x = static_cast<int32_t>(a), y = static_cast<int32_t>(b);
        if (sub == 11) { // divi
            Dst(op) = static_cast<uint32_t>(y / x);
            return;
        }
        int32_t rest = y % x; // remi; modi has the divisor's sign
        if (sub == 9 && rest && (x ^ y) < 0) {
            rest += x;
        }
        Dst(op) = static_cast<uint32_t>(rest);
        return;
    }
    case 0x78:
        switch (sub) {
        case 11: cycles += 35; SetF(op, Src2F(op) / Src1F(op)); return; // divr
        case 12: cycles += 20; SetF(op, Src2F(op) * Src1F(op)); return; // mulr
        case 13: cycles += 10; SetF(op, Src2F(op) - Src1F(op)); return; // subr
        case 15: cycles += 10; SetF(op, Src2F(op) + Src1F(op)); return; // addr
        default: Unknown(op); return;
        }
    case 0x79:
        switch (sub) {
        case 11: cycles += 77; SetL(op, Src2L(op) / Src1L(op)); return; // divrl
        case 12: cycles += 36; SetL(op, Src2L(op) * Src1L(op)); return; // mulrl
        case 13: cycles += 13; SetL(op, Src2L(op) - Src1L(op)); return; // subrl
        case 15: cycles += 13; SetL(op, Src2L(op) + Src1L(op)); return; // addrl
        default: Unknown(op); return;
        }

    // (a load that has to wait leaves its register alone: Stall)
    case 0x80: { const uint32_t a = Address(op, extra), v = Read8(a); Loads(op, a, 1, reg); if (!stalled) { r[reg] = v; } return; } // ldob
    case 0x88: { const uint32_t a = Address(op, extra), v = Read16(a); Loads(op, a, 1, reg); if (!stalled) { r[reg] = v; } return; } // ldos
    case 0x90: { const uint32_t a = Address(op, extra), v = Read32(a); Loads(op, a, 1, reg); if (!stalled) { r[reg] = v; } return; } // ld
    case 0xC0: { const uint32_t a = Address(op, extra), v = Read8(a); Loads(op, a, 1, reg); if (!stalled) { r[reg] = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(v))); } return; } // ldib
    case 0xC8: { const uint32_t a = Address(op, extra), v = Read16(a); Loads(op, a, 1, reg); if (!stalled) { r[reg] = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(v))); } return; } // ldis
    case 0x82: case 0xC2: { const uint32_t a = Address(op, extra); Stores(op, a, 1); Write8(a, r[reg]); return; } // stob, stib
    case 0x8A: case 0xCA: { const uint32_t a = Address(op, extra); Stores(op, a, 1); Write16(a, r[reg]); return; } // stos, stis
    case 0x92: { const uint32_t a = Address(op, extra); Stores(op, a, 1); Write32(a, r[reg]); return; } // st
    case 0x84: branch(2 + AddressTime(op), 0); ip = Address(op, extra); return;                                         // bx
    case 0x85: { branch(4 + AddressTime(op), 2); const uint32_t to = Address(op, extra); r[reg] = ip; ip = to; return; } // balx
    case 0x86: { const uint32_t to = Address(op, extra); Call(to, 0, r[SP]); return; }                                   // callx
    case 0x8C: cycles += AddressTime(op); r[reg] = Address(op, extra); return;                                           // lda
    case 0x98: { const uint32_t a = Address(op, extra), to = reg & 30; LoadMany<2>(a, to); Loads(op, a, 2, to); return; } // ldl
    case 0xA0: { const uint32_t a = Address(op, extra), to = reg & 28; LoadMany<3>(a, to); Loads(op, a, 3, to); return; } // ldt
    case 0xB0: { const uint32_t a = Address(op, extra), to = reg & 28; LoadMany<4>(a, to); Loads(op, a, 4, to); return; } // ldq
    case 0x9A: { const uint32_t a = Address(op, extra); Stores(op, a, 2); StoreMany<2>(a, reg & 30); return; } // stl
    case 0xA2: { const uint32_t a = Address(op, extra); Stores(op, a, 3); StoreMany<3>(a, reg & 28); return; } // stt
    case 0xB2: { const uint32_t a = Address(op, extra); Stores(op, a, 4); StoreMany<4>(a, reg & 28); return; } // stq
    default: Rare(op); return;
    }
}

} // namespace mare
