// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The 8051's instructions (mcs51.h): in a header for the programs that are translated to be made of them (../ops.h). `code` is where an
// instruction's bytes come from.
#pragma once

#include "mcs51.h"

#include <utility>

namespace mare {

inline void Mcs51::Add(uint8_t v, unsigned carry) {
    const unsigned a = S(kAcc), sum = a + v + carry;
    S(kPsw) = static_cast<uint8_t>((S(kPsw) & ~(kCarry | kHalf | kOver)) | (sum > 0xFF ? kCarry : 0) | ((a & 15) + (v & 15u) + carry > 15 ? kHalf : 0) |
                                   (~(a ^ v) & (a ^ sum) & 0x80 ? kOver : 0));
    S(kAcc) = static_cast<uint8_t>(sum);
}

inline void Mcs51::Subtract(uint8_t v) {
    const unsigned a = S(kAcc), borrow = S(kPsw) >> 7, left = a - v - borrow;
    S(kPsw) = static_cast<uint8_t>((S(kPsw) & ~(kCarry | kHalf | kOver)) | (left > 0xFF ? kCarry : 0) | ((a & 15) < (v & 15u) + borrow ? kHalf : 0) |
                                   ((a ^ v) & (a ^ left) & 0x80 ? kOver : 0));
    S(kAcc) = static_cast<uint8_t>(left);
}

template <class Code> [[gnu::always_inline]] inline void Mcs51::One(Code code) {
    const uint32_t start = m_pc;
    const auto byte = [&](uint32_t n) -> uint8_t {
        if constexpr (Code::kFixed) {
            return Code::Byte(n);
        } else {
            return code.Arg8(*this, start + n);
        }
    };
    const uint8_t op = byte(0);
    uint8_t &a = S(kAcc);
    const unsigned low = op & 15, n = op & 7, i = op & 1;
    unsigned length = 1, time = 1;
    // (the program counter is past the instruction before it does its work)
    const auto size = [&](unsigned bytes, unsigned machineCycles) {
        length = bytes;
        time = machineCycles;
        m_pc = static_cast<uint16_t>(start + bytes);
    };
    const auto jump = [&](bool go) { // (its last byte is how far)
        if (go) {
            m_pc = static_cast<uint16_t>(m_pc + static_cast<int8_t>(byte(length - 1)));
        }
    };
    const auto carry = [&](bool on) { S(kPsw) = static_cast<uint8_t>((S(kPsw) & ~kCarry) | (on ? kCarry : 0)); };
    const bool c = S(kPsw) & kCarry;
    size(1, 1);
    if ((op & 0x1F) == 0x01 || (op & 0x1F) == 0x11) { // ajmp, acall
        size(2, 2);
        const uint16_t to = static_cast<uint16_t>((m_pc & 0xF800) | (op >> 5) << 8 | byte(1));
        if (op & 0x10) {
            Call(to);
        } else {
            m_pc = to;
        }
    } else if (low >= 4 && (op >> 4 <= 6 || op >> 4 == 9)) {
        // A and one of: a byte of the instruction (4), a direct address (5), @Ri (6, 7), Rn
        const unsigned row = op >> 4;
        if (row <= 1) { // inc, dec
            const uint8_t by = row ? 0xFF : 1;
            if (low == 4) {
                a = static_cast<uint8_t>(a + by);
            } else if (low == 5) {
                size(2, 1);
                Store(byte(1), static_cast<uint8_t>(Load(byte(1), true) + by));
            } else {
                uint8_t &r = low < 8 ? At(i) : R(n);
                r = static_cast<uint8_t>(r + by);
            }
        } else {
            if (low < 6) {
                size(2, 1);
            }
            const uint8_t v = low == 4 ? byte(1) : low == 5 ? Load(byte(1)) : low < 8 ? At(i) : R(n);
            switch (row) {
            case 2: Add(v, 0); break;
            case 3: Add(v, c); break;
            case 4: a |= v; break;
            case 5: a &= v; break;
            case 6: a ^= v; break;
            default: Subtract(v); break;
            }
        }
    } else if (low >= 6) { // moves and the like of @Ri and Rn
        const auto r = [&]() -> uint8_t & { return low < 8 ? At(i) : R(n); };
        switch (op >> 4) {
        case 0x7: size(2, 1); r() = byte(1); break;
        case 0x8: size(2, 2); Store(byte(1), r()); break;
        case 0xA: size(2, 2); r() = Load(byte(1)); break;
        case 0xB: { // cjne
            size(3, 2);
            const uint8_t v = r();
            carry(v < byte(1));
            jump(v != byte(1));
            break;
        }
        case 0xC: std::swap(a, r()); break;
        case 0xD:
            if (low < 8) { // xchd
                const uint8_t v = r();
                r() = static_cast<uint8_t>((v & 0xF0) | (a & 0x0F));
                a = static_cast<uint8_t>((a & 0xF0) | (v & 0x0F));
            } else {
                size(2, 2);
                jump(--R(n) != 0);
            }
            break;
        case 0xE: a = r(); break;
        default: r() = a; break;
        }
    } else {
        switch (op) {
        case 0x00: break;
        case 0x02: size(3, 2); m_pc = static_cast<uint16_t>(byte(1) << 8 | byte(2)); break;
        case 0x12: size(3, 2); Call(static_cast<uint16_t>(byte(1) << 8 | byte(2))); break;
        case 0x22:
        case 0x32: { // ret, reti
            time = 2;
            const uint8_t high = Pop();
            m_pc = static_cast<uint16_t>(high << 8 | Pop());
            if (op == 0x32) {
                m_serving = m_serving & 2 ? m_serving & 1 : 0;
                m_hold = m_check = true;
            }
            break;
        }
        case 0x03: a = static_cast<uint8_t>(a >> 1 | a << 7); break;
        case 0x13: {
            const bool out = a & 1;
            a = static_cast<uint8_t>(a >> 1 | (c ? 0x80 : 0));
            carry(out);
            break;
        }
        case 0x23: a = static_cast<uint8_t>(a << 1 | a >> 7); break;
        case 0x33: {
            const bool out = a & 0x80;
            a = static_cast<uint8_t>(a << 1 | (c ? 1 : 0));
            carry(out);
            break;
        }
        case 0x10: // jbc
            size(3, 2);
            if (LoadBit(byte(1), true)) {
                StoreBit(byte(1), false);
                jump(true);
            }
            break;
        case 0x20: size(3, 2); jump(LoadBit(byte(1))); break;
        case 0x30: size(3, 2); jump(!LoadBit(byte(1))); break;
        case 0x40: size(2, 2); jump(c); break;
        case 0x50: size(2, 2); jump(!c); break;
        case 0x60: size(2, 2); jump(!a); break;
        case 0x70: size(2, 2); jump(a); break;
        case 0x80: size(2, 2); jump(true); break;
        case 0x73: time = 2; m_pc = static_cast<uint16_t>(Dptr() + a); break;
        case 0x42: size(2, 1); Store(byte(1), Load(byte(1), true) | a); break;
        case 0x52: size(2, 1); Store(byte(1), Load(byte(1), true) & a); break;
        case 0x62: size(2, 1); Store(byte(1), Load(byte(1), true) ^ a); break;
        case 0x43: size(3, 2); Store(byte(1), Load(byte(1), true) | byte(2)); break;
        case 0x53: size(3, 2); Store(byte(1), Load(byte(1), true) & byte(2)); break;
        case 0x63: size(3, 2); Store(byte(1), Load(byte(1), true) ^ byte(2)); break;
        case 0x72: size(2, 2); carry(c | LoadBit(byte(1))); break;
        case 0xA0: size(2, 2); carry(c | !LoadBit(byte(1))); break;
        case 0x82: size(2, 2); carry(c & LoadBit(byte(1))); break;
        case 0xB0: size(2, 2); carry(c & !LoadBit(byte(1))); break;
        case 0xA2: size(2, 1); carry(LoadBit(byte(1))); break;
        case 0x92: size(2, 2); StoreBit(byte(1), c); break;
        case 0xB2: size(2, 1); StoreBit(byte(1), !LoadBit(byte(1), true)); break;
        case 0xC2: size(2, 1); StoreBit(byte(1), false); break;
        case 0xD2: size(2, 1); StoreBit(byte(1), true); break;
        case 0xB3: carry(!c); break;
        case 0xC3: carry(false); break;
        case 0xD3: carry(true); break;
        case 0x74: size(2, 1); a = byte(1); break;
        case 0x75: size(3, 2); Store(byte(1), byte(2)); break;
        case 0x85: size(3, 2); Store(byte(2), Load(byte(1))); break; // (the source comes first)
        case 0x83: time = 2; a = read_arg8(static_cast<uint16_t>(m_pc + a)); break;
        case 0x93: time = 2; a = read_arg8(static_cast<uint16_t>(Dptr() + a)); break;
        case 0x84: { // div
            time = 4;
            const uint8_t b = S(kB);
            S(kPsw) = static_cast<uint8_t>((S(kPsw) & ~(kCarry | kOver)) | (b ? 0 : kOver));
            if (b) {
                S(kB) = a % b;
                a = a / b;
            }
            break;
        }
        case 0xA4: { // mul
            time = 4;
            const unsigned product = a * S(kB);
            S(kPsw) = static_cast<uint8_t>((S(kPsw) & ~(kCarry | kOver)) | (product > 0xFF ? kOver : 0));
            a = static_cast<uint8_t>(product);
            S(kB) = static_cast<uint8_t>(product >> 8);
            break;
        }
        case 0x90: size(3, 2); S(kDph) = byte(1); S(kDpl) = byte(2); break;
        case 0xA3: {
            time = 2;
            const uint16_t next = static_cast<uint16_t>(Dptr() + 1);
            S(kDph) = static_cast<uint8_t>(next >> 8);
            S(kDpl) = static_cast<uint8_t>(next);
            break;
        }
        case 0xB4:
        case 0xB5: {
            size(3, 2);
            const uint8_t v = op & 1 ? Load(byte(1)) : byte(1);
            carry(a < v);
            jump(a != v);
            break;
        }
        case 0xC0: size(2, 2); Push(Load(byte(1))); break;
        case 0xD0: size(2, 2); Store(byte(1), Pop()); break;
        case 0xC4: a = static_cast<uint8_t>(a << 4 | a >> 4); break;
        case 0xC5: {
            size(2, 1);
            const uint8_t v = Load(byte(1));
            Store(byte(1), a);
            a = v;
            break;
        }
        case 0xD4: { // da
            unsigned v = a;
            if ((v & 15) > 9 || S(kPsw) & kHalf) {
                v += 6;
            }
            if (v > 0x9F || c) {
                v += 0x60;
            }
            a = static_cast<uint8_t>(v);
            carry(c || v > 0xFF);
            break;
        }
        case 0xD5: {
            size(3, 2);
            const uint8_t v = static_cast<uint8_t>(Load(byte(1), true) - 1);
            Store(byte(1), v);
            jump(v);
            break;
        }
        case 0xE4: a = 0; break;
        case 0xF4: a = static_cast<uint8_t>(~a); break;
        case 0xE5: size(2, 1); a = Load(byte(1)); break;
        case 0xF5: size(2, 1); Store(byte(1), a); break;
        case 0xE0:
        case 0xE2:
        case 0xE3: time = 2; a = 0xFF; unknown++; break; // movx: there is nothing there
        case 0xF0:
        case 0xF2:
        case 0xF3: time = 2; unknown++; break;
        default: unknown++; break; // (A5)
        }
    }
    Count(time);
}

} // namespace mare
