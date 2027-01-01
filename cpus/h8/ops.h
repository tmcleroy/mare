// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The H8/3002's instructions (h83002.h): in a header for the programs that are translated to be made of them (../ops.h). `code` is where an
// instruction's bytes come from.
#pragma once

#include "h83002.h"

#include <algorithm>
#include <utility>

namespace mare {

inline void H83002::Logic(uint32_t v, int bits) {
    m_ccr = static_cast<uint8_t>((m_ccr & ~(kN | kZ | kV)) | (v & Mask(bits) ? 0 : kZ) | (v & Top(bits) ? kN : 0));
}

inline uint32_t H83002::Add(uint32_t a, uint32_t b, int bits) {
    const uint32_t mask = Mask(bits), top = Top(bits), half = mask >> 4;
    a &= mask;
    b &= mask;
    const uint32_t v = (a + b) & mask;
    m_ccr = static_cast<uint8_t>((m_ccr & ~(kC | kV | kZ | kN | kH)) | (v < a ? kC : 0) | (~(a ^ b) & (a ^ v) & top ? kV : 0) | (v ? 0 : kZ) |
                                 (v & top ? kN : 0) | ((a & half) + (b & half) > half ? kH : 0));
    return v;
}

inline uint32_t H83002::Sub(uint32_t a, uint32_t b, int bits) {
    const uint32_t mask = Mask(bits), top = Top(bits), half = mask >> 4;
    a &= mask;
    b &= mask;
    const uint32_t v = (a - b) & mask;
    m_ccr = static_cast<uint8_t>((m_ccr & ~(kC | kV | kZ | kN | kH)) | (a < b ? kC : 0) | ((a ^ b) & (a ^ v) & top ? kV : 0) | (v ? 0 : kZ) |
                                 (v & top ? kN : 0) | ((a & half) < (b & half) ? kH : 0));
    return v;
}

// With the carry, a byte: the zero flag is only ever cleared, for numbers longer than one
inline uint32_t H83002::AddX(uint32_t a, uint32_t b, bool subtract) {
    const uint32_t c = m_ccr & kC;
    a &= 0xFF;
    b &= 0xFF;
    const uint32_t v = subtract ? a - b - c : a + b + c;
    const uint32_t low = subtract ? (a & 15) - (b & 15) - c : (a & 15) + (b & 15) + c;
    const uint32_t over = (subtract ? a ^ b : ~(a ^ b)) & (a ^ v) & 0x80;
    m_ccr = static_cast<uint8_t>((m_ccr & ~(kC | kV | kN | kH | (v & 0xFF ? kZ : 0))) | (v & 0x100 ? kC : 0) | (over ? kV : 0) | (v & 0x80 ? kN : 0) |
                                 (low & 0x10 ? kH : 0));
    return v;
}

inline uint32_t H83002::Inc(uint32_t a, uint32_t by, int bits, bool subtract) {
    const uint32_t mask = Mask(bits), top = Top(bits);
    a &= mask;
    const uint32_t v = (subtract ? a - by : a + by) & mask;
    const bool over = subtract ? (a & top) && !(v & top) : !(a & top) && (v & top);
    m_ccr = static_cast<uint8_t>((m_ccr & ~(kV | kZ | kN)) | (over ? kV : 0) | (v ? 0 : kZ) | (v & top ? kN : 0));
    return v;
}

// 0 SHLL, 1 SHAL, 2 SHLR, 3 SHAR, 4 ROTXL, 5 ROTL, 6 ROTXR, 7 ROTR, by one
inline uint32_t H83002::Shift(int kind, uint32_t v, int bits) {
    const uint32_t mask = Mask(bits), top = Top(bits);
    v &= mask;
    const uint32_t carry = m_ccr & kC;
    const bool right = kind & 2, out = right ? v & 1 : v & top;
    uint32_t r = right ? v >> 1 : (v << 1) & mask, in = 0;
    switch (kind) {
    case 3: in = v & top ? 1 : 0; break;
    case 4:
    case 6: in = carry; break;
    case 5:
    case 7: in = out; break;
    default: break;
    }
    r |= in ? (right ? top : 1) : 0;
    const bool over = kind == 1 && ((v ^ r) & top);
    m_ccr = static_cast<uint8_t>((m_ccr & ~(kC | kV | kZ | kN)) | (out ? kC : 0) | (over ? kV : 0) | (r ? 0 : kZ) | (r & top ? kN : 0));
    return r;
}

inline bool H83002::Condition(int which) const {
    const bool c = m_ccr & kC, z = m_ccr & kZ, n = m_ccr & kN, v = m_ccr & kV;
    bool is = false;
    switch (which >> 1) {
    case 0: is = true; break;
    case 1: is = !(c || z); break;
    case 2: is = !c; break;
    case 3: is = !z; break;
    case 4: is = !v; break;
    case 5: is = !n; break;
    case 6: is = n == v; break;
    default: is = !z && n == v; break;
    }
    return is != (which & 1);
}

// The operations on one bit of a byte, by their word (60-63, 67 and 70-77): whether it changes the byte
inline void H83002::Bits(uint16_t op, uint8_t &v, int bit, bool &writes) {
    const uint8_t mask = static_cast<uint8_t>(1 << bit);
    const bool invert = op & 0x80, c = m_ccr & kC, value = ((v & mask) != 0) != invert;
    bool carry = c;
    writes = false;
    switch (op >> 8 & 0x17) {
    case 0x00:
    case 0x10: v |= mask; writes = true; return;
    case 0x01:
    case 0x11: v ^= mask; writes = true; return;
    case 0x02:
    case 0x12: v &= static_cast<uint8_t>(~mask); writes = true; return;
    case 0x03:
    case 0x13: m_ccr = static_cast<uint8_t>((m_ccr & ~kZ) | (v & mask ? 0 : kZ)); return;
    case 0x07: v = static_cast<uint8_t>((v & ~mask) | (c != invert ? mask : 0)); writes = true; return;
    case 0x14: carry = c || value; break;
    case 0x15: carry = c != value; break;
    case 0x16: carry = c && value; break;
    default: carry = value; break;
    }
    m_ccr = static_cast<uint8_t>((m_ccr & ~kC) | (carry ? kC : 0));
}

template <class Code>
[[gnu::always_inline]] inline uint16_t H83002::Fetch(Code code) {
    const uint32_t a = m_pc & 0xFFFFFE;
    cycles += static_cast<uint64_t>(States(a, true));
    m_pc = (m_pc + 2) & 0xFFFFFF;
    return code.High16(*this, a);
}

template <class Code>
[[gnu::always_inline]] inline void H83002::BitsAt(Code code, uint32_t address, bool) {
    const uint16_t op = Fetch(code);
    const int kind = op >> 8;
    if (!((kind >= 0x60 && kind <= 0x63) || kind == 0x67 || (kind >= 0x70 && kind <= 0x77))) {
        Illegal(op);
        return;
    }
    uint8_t v = Load8(address);
    bool writes = false;
    Bits(op, v, kind < 0x64 ? R8(op >> 4 & 15) & 7 : op >> 4 & 7, writes);
    if (writes) {
        Store8(address, v);
    }
}

// Those that begin with 01: whole registers to and from memory, the flags likewise, signed multiplication and division
template <class Code>
[[gnu::always_inline]] inline void H83002::Extended(Code code, uint16_t word) {
    const uint16_t op = Code::kFixed ? Code::kWord : word;
    const int kind = op & 0xFF;
    if (kind == 0x80) {
        m_asleep = true;
        m_check = true;
        return;
    }
    const uint16_t next = Fetch(code);
    const int from = next >> 4 & 15, to = next & 15;
    if (kind == 0x00 || kind == 0x40) {
        const bool flags = kind == 0x40;
        bool store = next & 0x80;
        const int base = next >> 4 & 7;
        int reg = to & 7;
        uint32_t at = 0;
        switch (next >> 8) {
        case 0x69: at = er[base]; break;
        case 0x6B:
            at = Fetch(code);
            at = next & 0x20 ? at << 16 | Fetch(code) : Signed16(at);
            break;
        case 0x6D: {
            const uint32_t size = flags ? 2 : 4;
            const uint32_t value = er[reg];
            Inner(2);
            if (store) {
                er[base] -= size;
                if (flags) {
                    Store16(er[base], static_cast<uint16_t>(m_ccr << 8 | m_ccr));
                } else {
                    Store32(er[base], value);
                    Logic(value, 32);
                }
            } else if (flags) {
                m_ccr = static_cast<uint8_t>(Load16(er[base]) >> 8);
                er[base] += size;
                m_check = m_hold = true;
            } else {
                const uint32_t v = Load32(er[base]);
                er[base] += size;
                er[reg] = v;
                Logic(v, 32);
            }
            return;
        }
        case 0x6F: at = er[base] + Signed16(Fetch(code)); break;
        case 0x78: {
            const uint16_t third = Fetch(code);
            store = third & 0x80;
            reg = third & 7;
            at = Fetch(code);
            at = er[base] + (at << 16 | Fetch(code));
            break;
        }
        default: Illegal(next); return;
        }
        if (flags) {
            if (store) {
                Store16(at, static_cast<uint16_t>(m_ccr << 8 | m_ccr));
            } else {
                m_ccr = static_cast<uint8_t>(Load16(at) >> 8);
                m_check = m_hold = true;
            }
        } else {
            if (store) {
                Store32(at, er[reg]);
            } else {
                er[reg] = Load32(at);
            }
            Logic(er[reg], 32);
        }
        return;
    }
    auto divided = [this](int32_t q, bool none) { m_ccr = static_cast<uint8_t>((m_ccr & ~(kZ | kN)) | (none ? kZ : 0) | (!none && q < 0 ? kN : 0)); };
    auto product = [this](uint32_t v, uint32_t top) { m_ccr = static_cast<uint8_t>((m_ccr & ~(kZ | kN)) | (v ? 0 : kZ) | (v & top ? kN : 0)); };
    switch (kind << 8 | next >> 8) {
    case 0xC050: {
        const uint32_t v = static_cast<uint32_t>(static_cast<int8_t>(R16(to)) * static_cast<int8_t>(R8(from))) & 0xFFFF;
        W16(to, v);
        product(v, 0x8000);
        Inner(12);
        return;
    }
    case 0xC052: {
        const uint32_t v = static_cast<uint32_t>(static_cast<int16_t>(er[to & 7]) * static_cast<int16_t>(R16(from)));
        er[to & 7] = v;
        product(v, 0x80000000);
        Inner(20);
        return;
    }
    case 0xD051: {
        const int32_t a = static_cast<int16_t>(R16(to)), b = static_cast<int8_t>(R8(from));
        divided(b ? a / b : 0, !b);
        if (b) {
            W16(to, static_cast<uint32_t>((a / b & 0xFF) | (a % b & 0xFF) << 8));
        }
        Inner(12);
        return;
    }
    case 0xD053: {
        const int64_t a = static_cast<int32_t>(er[to & 7]), b = static_cast<int16_t>(R16(from));
        const int64_t q = b ? a / b : 0;
        divided(q < 0 ? -1 : 0, !b);
        if (b) {
            er[to & 7] = static_cast<uint32_t>((q & 0xFFFF) | (a % b & 0xFFFF) << 16);
        }
        Inner(20);
        return;
    }
    case 0xF064: Logic(er[to & 7] |= er[from & 7], 32); return;
    case 0xF065: Logic(er[to & 7] ^= er[from & 7], 32); return;
    case 0xF066: Logic(er[to & 7] &= er[from & 7], 32); return;
    default: Illegal(next); return;
    }
}

// Those of 5x: unsigned multiplication and division, jumps and calls
template <class Code>
[[gnu::always_inline]] inline void H83002::Far(Code code, uint16_t word) {
    const uint16_t op = Code::kFixed ? Code::kWord : word;
    const int high = op >> 4 & 15, low = op & 15;
    uint32_t &whole = er[low & 7];
    auto divisor = [this](uint32_t d, uint32_t top) { m_ccr = static_cast<uint8_t>((m_ccr & ~(kZ | kN)) | (d ? 0 : kZ) | (d & top ? kN : 0)); };
    switch (op >> 8) {
    case 0x50: W16(low, (R16(low) & 0xFFu) * R8(high)); Inner(12); return;
    case 0x51: {
        const uint32_t a = R16(low), b = R8(high);
        divisor(b, 0x80);
        if (b) {
            W16(low, (a / b & 0xFF) | (a % b) << 8);
        }
        Inner(12);
        return;
    }
    case 0x52: whole = (whole & 0xFFFF) * R16(high); Inner(20); return;
    case 0x53: {
        const uint32_t a = whole, b = R16(high);
        divisor(b, 0x8000);
        if (b) {
            whole = (a / b & 0xFFFF) | (a % b) << 16;
        }
        Inner(20);
        return;
    }
    case 0x54:
        Waste();
        m_pc = Load32(er[7]) & 0xFFFFFF;
        er[7] += 4;
        Inner(2);
        return;
    case 0x55: {
        Waste();
        Push32(m_pc);
        m_pc = (m_pc + Signed8(op)) & 0xFFFFFF;
        return;
    }
    case 0x56: {
        Waste();
        const uint32_t v = Load32(er[7]);
        er[7] += 4;
        m_ccr = static_cast<uint8_t>(v >> 24);
        m_pc = v & 0xFFFFFF;
        Inner(2);
        m_check = true;
        return;
    }
    case 0x57:
        Waste();
        Inner(4);
        Exception(8 + (op >> 4 & 3));
        return;
    case 0x58: {
        const uint32_t by = Signed16(Fetch(code));
        Inner(2);
        if (Condition(high)) {
            m_pc = (m_pc + by) & 0xFFFFFF;
        }
        return;
    }
    case 0x59: Waste(); m_pc = er[high & 7] & 0xFFFFFF; return;
    case 0x5A:
    case 0x5E: {
        const uint32_t at = static_cast<uint32_t>(op & 0xFF) << 16 | Fetch(code);
        Inner(2);
        if (op & 0x400) {
            Push32(m_pc);
        }
        m_pc = at;
        return;
    }
    case 0x5B:
    case 0x5F: {
        Waste();
        const uint32_t at = Load32(op & 0xFF) & 0xFFFFFF;
        if (op & 0x400) {
            Push32(m_pc);
        } else {
            Inner(2);
        }
        m_pc = at;
        return;
    }
    case 0x5C: {
        const uint32_t by = Signed16(Fetch(code));
        Inner(2);
        Push32(m_pc);
        m_pc = (m_pc + by) & 0xFFFFFF;
        return;
    }
    default: { // 5D
        Waste();
        const uint32_t at = er[high & 7] & 0xFFFFFF;
        Push32(m_pc);
        m_pc = at;
        return;
    }
    }
}

template <class Code>
[[gnu::always_inline]] inline void H83002::One(Code code) {
    const uint16_t word = Fetch(code), op = Code::kFixed ? Code::kWord : word; // (known already when it is compiled: what is not its is left out)
    const int high = op >> 4 & 15, low = op & 15;
    uint32_t &whole = er[low & 7];
    switch (op >> 8) {
    case 0x00: return;
    case 0x01: Extended(code, op); return;
    case 0x02: W8(low, m_ccr); return;
    case 0x03: m_ccr = R8(low); m_check = m_hold = true; return;
    case 0x04: m_ccr |= static_cast<uint8_t>(op); m_check = m_hold = true; return;
    case 0x05: m_ccr ^= static_cast<uint8_t>(op); m_check = m_hold = true; return;
    case 0x06: m_ccr &= static_cast<uint8_t>(op); m_check = m_hold = true; return;
    case 0x07: m_ccr = op & 0xFF; m_check = m_hold = true; return;
    case 0x08: W8(low, Add(R8(low), R8(high), 8)); return;
    case 0x09: W16(low, Add(R16(low), R16(high), 16)); return;
    case 0x0A:
    case 0x1A: {
        const bool subtract = op & 0x1000;
        if (op & 0x80) {
            whole = subtract ? Sub(whole, er[high & 7], 32) : Add(whole, er[high & 7], 32);
        } else {
            W8(low, Inc(R8(low), 1, 8, subtract));
        }
        return;
    }
    case 0x0B:
    case 0x1B: {
        const bool subtract = op & 0x1000;
        switch (high) {
        case 0x0: whole += subtract ? -1u : 1u; return;
        case 0x8: whole += subtract ? -2u : 2u; return;
        case 0x9: whole += subtract ? -4u : 4u; return;
        case 0x5:
        case 0xD: W16(low, Inc(R16(low), high & 8 ? 2 : 1, 16, subtract)); return;
        case 0x7:
        case 0xF: whole = Inc(whole, high & 8 ? 2 : 1, 32, subtract); return;
        default: Illegal(op); return;
        }
    }
    case 0x0C: {
        const uint8_t v = R8(high);
        W8(low, v);
        Logic(v, 8);
        return;
    }
    case 0x0D: {
        const uint16_t v = R16(high);
        W16(low, v);
        Logic(v, 16);
        return;
    }
    case 0x0E: W8(low, AddX(R8(low), R8(high), false)); return;
    case 0x1E: W8(low, AddX(R8(low), R8(high), true)); return;
    case 0x0F:
    case 0x1F: {
        const bool subtract = op & 0x1000;
        if (op & 0x80) {
            if (subtract) {
                Sub(whole, er[high & 7], 32);
            } else {
                whole = er[high & 7];
                Logic(whole, 32);
            }
            return;
        }
        // To decimal, after an addition or subtraction of two decimal bytes
        uint32_t v = R8(low);
        bool carry = m_ccr & kC;
        if (subtract) {
            v -= (m_ccr & kH ? 6 : 0) + (carry ? 0x60 : 0);
        } else {
            const uint32_t by = ((m_ccr & kH) || (v & 15) > 9 ? 6 : 0) + (carry || v > 0x99 ? 0x60 : 0);
            carry = by >= 0x60;
            v += by;
        }
        W8(low, v);
        const uint8_t over = m_ccr & kV;
        Logic(v, 8);
        m_ccr = static_cast<uint8_t>((m_ccr & ~kC) | (carry ? kC : 0) | over);
        return;
    }
    case 0x10:
    case 0x11:
    case 0x12:
    case 0x13: {
        const int kind = (op >> 8 & 3) << 1 | (op >> 7 & 1);
        switch (high & 7) {
        case 0: W8(low, Shift(kind, R8(low), 8)); return;
        case 1: W16(low, Shift(kind, R16(low), 16)); return;
        case 3: whole = Shift(kind, whole, 32); return;
        default: Illegal(op); return;
        }
    }
    case 0x14: W8(low, R8(low) | R8(high)); Logic(R8(low), 8); return;
    case 0x15: W8(low, R8(low) ^ R8(high)); Logic(R8(low), 8); return;
    case 0x16: W8(low, R8(low) & R8(high)); Logic(R8(low), 8); return;
    case 0x17:
        switch (high) {
        case 0x0: W8(low, ~R8(low) & 0xFFu); Logic(R8(low), 8); return;
        case 0x1: W16(low, ~R16(low) & 0xFFFFu); Logic(R16(low), 16); return;
        case 0x3: whole = ~whole; Logic(whole, 32); return;
        case 0x5: W16(low, R16(low) & 0xFF); Logic(R16(low), 16); return;
        case 0x7: whole &= 0xFFFF; Logic(whole, 32); return;
        case 0x8: W8(low, Sub(0, R8(low), 8)); return;
        case 0x9: W16(low, Sub(0, R16(low), 16)); return;
        case 0xB: whole = Sub(0, whole, 32); return;
        case 0xD: W16(low, Signed8(R16(low)) & 0xFFFF); Logic(R16(low), 16); return;
        case 0xF: whole = Signed16(whole); Logic(whole, 32); return;
        default: Illegal(op); return;
        }
    case 0x18: W8(low, Sub(R8(low), R8(high), 8)); return;
    case 0x19: W16(low, Sub(R16(low), R16(high), 16)); return;
    case 0x1C: Sub(R8(low), R8(high), 8); return;
    case 0x1D: Sub(R16(low), R16(high), 16); return;
    default: break;
    }

    const int byte = op >> 8 & 15;
    switch (op >> 12) {
    case 0x2: {
        const uint8_t v = Load8(0xFFFF00 | (op & 0xFF));
        W8(byte, v);
        Logic(v, 8);
        return;
    }
    case 0x3: Logic(R8(byte), 8); Store8(0xFFFF00 | (op & 0xFF), R8(byte)); return;
    case 0x4:
        Waste();
        if (Condition(byte)) {
            m_pc = (m_pc + Signed8(op)) & 0xFFFFFF;
        }
        return;
    case 0x5: Far(code, op); return;
    case 0x8: W8(byte, Add(R8(byte), op, 8)); return;
    case 0x9: W8(byte, AddX(R8(byte), op, false)); return;
    case 0xA: Sub(R8(byte), op, 8); return;
    case 0xB: W8(byte, AddX(R8(byte), op, true)); return;
    case 0xC: W8(byte, R8(byte) | (op & 0xFF)); Logic(R8(byte), 8); return;
    case 0xD: W8(byte, R8(byte) ^ (op & 0xFF)); Logic(R8(byte), 8); return;
    case 0xE: W8(byte, R8(byte) & (op & 0xFF)); Logic(R8(byte), 8); return;
    case 0xF: W8(byte, op); Logic(op, 8); return;
    default: break;
    }

    // Memory by registers (6 and 7)
    const int kind = op >> 8;
    const int base = high & 7;
    const bool store = op & 0x80;
    auto move = [&](uint32_t at, bool word, bool out, int reg) {
        if (word) {
            const uint16_t v = out ? R16(reg) : Load16(at);
            Logic(v, 16);
            if (out) {
                Store16(at, v);
            } else {
                W16(reg, v);
            }
        } else {
            const uint8_t v = out ? R8(reg) : Load8(at);
            Logic(v, 8);
            if (out) {
                Store8(at, v);
            } else {
                W8(reg, v);
            }
        }
    };
    switch (kind) {
    case 0x60: case 0x61: case 0x62: case 0x63: case 0x67:
    case 0x70: case 0x71: case 0x72: case 0x73: case 0x74: case 0x75: case 0x76: case 0x77: {
        uint8_t v = R8(low);
        bool writes = false;
        Bits(op, v, kind < 0x64 ? R8(high) & 7 : base, writes);
        if (writes) {
            W8(low, v);
        }
        return;
    }
    case 0x64: W16(low, R16(low) | R16(high)); Logic(R16(low), 16); return;
    case 0x65: W16(low, R16(low) ^ R16(high)); Logic(R16(low), 16); return;
    case 0x66: W16(low, R16(low) & R16(high)); Logic(R16(low), 16); return;
    case 0x68: case 0x69: move(er[base], kind & 1, store, low); return;
    case 0x6A: case 0x6B: {
        uint32_t at = Fetch(code);
        at = high & 2 ? at << 16 | Fetch(code) : Signed16(at);
        move(at, kind & 1, store, low);
        return;
    }
    case 0x6C: case 0x6D: {
        const bool word = kind & 1;
        const uint32_t size = word ? 2 : 1;
        Inner(2);
        if (store) {
            const uint16_t v = word ? R16(low) : R8(low); // (as it was before the register went down)
            er[base] -= size;
            Logic(v, word ? 16 : 8);
            if (word) {
                Store16(er[base], v);
            } else {
                Store8(er[base], static_cast<uint8_t>(v));
            }
        } else {
            const uint32_t at = er[base];
            er[base] += size;
            move(at, word, false, low);
        }
        return;
    }
    case 0x6E: case 0x6F: move(er[base] + Signed16(Fetch(code)), kind & 1, store, low); return;
    case 0x78: {
        const uint16_t next = Fetch(code);
        uint32_t at = Fetch(code);
        at = er[base] + (at << 16 | Fetch(code));
        if ((next >> 8 & 0xFE) != 0x6A) {
            Illegal(next);
            return;
        }
        move(at, next & 0x100, next & 0x80, next & 15);
        return;
    }
    case 0x79: {
        const uint16_t by = Fetch(code);
        switch (high) {
        case 0: W16(low, by); Logic(by, 16); return;
        case 1: W16(low, Add(R16(low), by, 16)); return;
        case 2: Sub(R16(low), by, 16); return;
        case 3: W16(low, Sub(R16(low), by, 16)); return;
        case 4: W16(low, R16(low) | by); Logic(R16(low), 16); return;
        case 5: W16(low, R16(low) ^ by); Logic(R16(low), 16); return;
        case 6: W16(low, R16(low) & by); Logic(R16(low), 16); return;
        default: Illegal(op); return;
        }
    }
    case 0x7A: {
        uint32_t by = Fetch(code);
        by = by << 16 | Fetch(code);
        switch (high) {
        case 0: whole = by; Logic(by, 32); return;
        case 1: whole = Add(whole, by, 32); return;
        case 2: Sub(whole, by, 32); return;
        case 3: whole = Sub(whole, by, 32); return;
        case 4: Logic(whole |= by, 32); return;
        case 5: Logic(whole ^= by, 32); return;
        case 6: Logic(whole &= by, 32); return;
        default: Illegal(op); return;
        }
    }
    case 0x7B: { // (bytes copied from (ER5) to (ER6), as many as R4 or its low byte says)
        const uint16_t next = Fetch(code);
        if ((op != 0x7B5C && op != 0x7BD4) || next != 0x598F) {
            Illegal(op);
            return;
        }
        const bool word = op == 0x7BD4;
        cycles += static_cast<uint64_t>(States(er[5], false) + States(er[6], false));
        while (word ? R16(4) : R8(12)) {
            Store8(er[6], Load8(er[5]));
            er[5]++;
            er[6]++;
            if (word) {
                W16(4, R16(4) - 1u);
                if (cycles >= m_event) { // (the longer one lets time pass; the interrupts wait here as after any instruction)
                    Update();
                }
            } else {
                W8(12, R8(12) - 1u);
            }
        }
        return;
    }
    case 0x7C: case 0x7D: BitsAt(code, er[base], kind & 1); return;
    case 0x7E: case 0x7F: BitsAt(code, 0xFFFF00 | (op & 0xFF), kind & 1); return;
    default: Illegal(op); return;
    }
}

} // namespace mare
