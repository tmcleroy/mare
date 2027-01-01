// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// One instruction of the MB86234 (mb86233.h): its word is a constant in translated code.
#pragma once

#include "mb86233.h"

#include <cmath>
#include <cstring>

namespace mare {

namespace tgp {
[[gnu::always_inline]] inline float F(uint32_t v) {
    float f;
    memcpy(&f, &v, 4);
    return f;
}
[[gnu::always_inline]] inline uint32_t U(float f) {
    uint32_t v;
    memcpy(&v, &f, 4);
    return v;
}
[[gnu::always_inline]] inline uint32_t Extend(uint32_t v, unsigned bits) {
    return static_cast<uint32_t>(static_cast<int32_t>(v << (32 - bits)) >> (32 - bits));
}
inline uint32_t Whole(float f) { // (what does not fit: 80000000)
    return f >= -2147483648.0f && f < 2147483648.0f ? static_cast<uint32_t>(static_cast<int32_t>(f)) : 0x80000000;
}
} // namespace tgp

inline Mb86233::Alu Mb86233::Sum(uint32_t alu) {
    using namespace tgp;
    Alu r;
    const auto whole = [&](uint32_t v) {
        r.d = v;
        r.flags = v ? (v >> 31 ? SGD : 0) : ZRD;
        r.what = 5;
    };
    const auto sum = [&](uint32_t v) {
        r.d = v;
        r.flags = v & 0x7FFFFFFF ? (v >> 31 ? SGD : 0) : ZRD;
        r.what = 13;
    };
    const auto product = [&] {
        r.p = U(F(m_a) * F(m_b));
        r.what |= 10;
    };
    switch (alu) {
    case 0x00: break;
    case 0x01: whole(m_d & m_a); break;
    case 0x02: whole(m_d | m_a); break;
    case 0x03: whole(m_d ^ m_a); break;
    case 0x04: whole(~m_d); break;
    case 0x05: sum(U(F(m_d) - F(m_a))); r.what = 12; break; // (compared: only the flags)
    case 0x06: sum(U(F(m_d) + F(m_a))); break;
    case 0x07: sum(U(F(m_d) - F(m_a))); break;
    case 0x08: product(); break;
    case 0x09: sum(U(F(m_d) + F(m_p))); product(); break;
    case 0x0A: sum(U(F(m_d) - F(m_p))); product(); break;
    case 0x0B: sum(m_d & 0x7FFFFFFF); break;
    case 0x0C: sum(U(F(m_d) + F(m_p))); break;
    case 0x0D: sum(m_p); product(); break;
    case 0x0E: whole(U(static_cast<float>(static_cast<int32_t>(m_d)))); break;
    case 0x0F: {
        const float v = F(m_d);
        const unsigned mode = m_m >> 1 & 3;
        whole(Whole(mode == 0 ? std::round(v) : mode == 1 ? std::ceil(v) : mode == 2 ? std::floor(v) : v));
        break;
    }
    case 0x10: sum(U(F(m_d) / F(m_a))); break;
    case 0x11: sum(m_d ? m_d ^ 0x80000000 : 0); break;
    case 0x13: sum(U(F(m_b) + F(m_a))); break;
    case 0x14: sum(U(F(m_b) - F(m_a))); break;
    case 0x16: whole(m_d >> (m_sft & 31)); break;
    case 0x17: case 0x19: whole(m_d << (m_sft & 31)); break;
    case 0x18: whole(static_cast<uint32_t>(static_cast<int32_t>(m_d) >> (m_sft & 31))); break;
    case 0x1A: whole(m_d + m_a); break;
    case 0x1B: whole(m_d - m_a); break;
    default: Unknown(alu << 21); break;
    }
    return r;
}
// (a sum of whole numbers is there before the move beside it writes, a floating one after, and takes a cycle more)
inline void Mb86233::Early(const Alu &a) {
    if (a.what && !(a.what & 8)) {
        m_d = a.d;
        m_flags = a.flags;
    }
}
inline void Mb86233::Late(const Alu &a) {
    if (a.what & 8) {
        if (a.what & 1) {
            m_d = a.d;
        }
        if (a.what & 2) {
            m_p = a.p;
        }
        if (a.what & 4) {
            m_flags = a.flags;
        }
        time += kCycle;
    }
}

inline uint16_t Mb86233::Place(uint32_t r, uint16_t b, uint16_t x) const {
    switch (r >> 7 & 3) {
    case 0: return r & 0x7F;
    case 1: case 2: return static_cast<uint16_t>((r & 0x7F) + b + x);
    default: return static_cast<uint16_t>((r & 0x20 ? 0 : b) + (r & 0x40 ? x & m_vsmr : x));
    }
}
inline void Mb86233::Step(uint32_t r, uint16_t &x, uint16_t i) {
    if (r & 0x100) {
        x = static_cast<uint16_t>(x + (r & 0x80 ? tgp::Extend(r, 5) : i));
    }
}

inline uint32_t Mb86233::ReadReg(uint32_t r) {
    const auto exponent = [](uint32_t v) { return v >> 23 & 0xFF; };
    const auto mantissa = [](uint32_t v) { return v & 0x80000000 ? v | 0x7F800000 : v & 0x807FFFFF; };
    switch (r & 0x3F) {
    case 0x00: return m_b0;
    case 0x01: return m_b1;
    case 0x02: return m_x0;
    case 0x03: return m_x1;
    case 0x0C: return m_c0;
    case 0x0D: return m_c1;
    case 0x10: return m_a;
    case 0x11: return exponent(m_a);
    case 0x12: return mantissa(m_a);
    case 0x13: return m_b;
    case 0x14: return exponent(m_b);
    case 0x15: return mantissa(m_b);
    case 0x19: return m_d;
    case 0x1A: return exponent(m_d);
    case 0x1B: return mantissa(m_d);
    case 0x1C: return m_p;
    case 0x1D: return exponent(m_p);
    case 0x1E: return mantissa(m_p);
    case 0x1F: return m_sft;
    case 0x21: return TakeWord();
    case 0x34: return m_rpc;
    default: Unknown(r); return 0;
    }
}
inline void Mb86233::WriteReg(uint32_t r, uint32_t v) {
    const auto exponent = [v](uint32_t &t) { t = (t & 0x807FFFFF) | (v & 0xFF) << 23; };
    const auto mantissa = [v](uint32_t &t) { t = (t & 0x7F800000) | (v & 0x00800000) << 8 | (v & 0x007FFFFF); };
    switch (r & 0x3F) {
    case 0x00: m_b0 = static_cast<uint16_t>(v); return;
    case 0x01: m_b1 = static_cast<uint16_t>(v); return;
    case 0x02: m_x0 = static_cast<uint16_t>(v); return;
    case 0x03: m_x1 = static_cast<uint16_t>(v); return;
    case 0x05: m_i0 = static_cast<uint16_t>(v); return;
    case 0x06: m_i1 = static_cast<uint16_t>(v); return;
    case 0x08: m_sp = static_cast<uint16_t>(v); return;
    case 0x0A: m_vsmr = static_cast<uint16_t>((8 << (v & 7)) - 1); return;
    case 0x0C: m_c0 = static_cast<uint8_t>(v); return;
    case 0x0D: m_c1 = static_cast<uint8_t>(v); return;
    case 0x0F: return;
    case 0x10: m_a = v; return;
    case 0x11: exponent(m_a); return;
    case 0x12: mantissa(m_a); return;
    case 0x13: m_b = v; return;
    case 0x14: exponent(m_b); return;
    case 0x15: mantissa(m_b); return;
    case 0x19: m_d = v; return;
    case 0x1A: exponent(m_d); return;
    case 0x1B: mantissa(m_d); return;
    case 0x1C: m_p = v; return;
    case 0x1D: exponent(m_p); return;
    case 0x1E: mantissa(m_p); return;
    case 0x1F: m_sft = static_cast<uint8_t>(v); return;
    case 0x20: return; // (lamps, or "busy")
    case 0x22: bus.Give(v); return;
    case 0x23: m_bank = v; return;
    case 0x34: m_rpc = static_cast<uint8_t>(v); return;
    case 0x3C: m_mask = static_cast<uint16_t>(v); return;
    default: Unknown(r); return;
    }
}

// `pc` is already past it. One that has to wait for a word leaves everything as it was, and sets `waiting`
inline void Mb86233::One(uint32_t op) {
    using tgp::Extend;
    const uint32_t r1 = op & 0x1FF, r2 = op >> 9 & 0x1FF, alu = op >> 21 & 0x1F, sub = op >> 18 & 7;
    time += kCycle;
    switch (op >> 26) {
    case 0x00: { // lab: two words into a and b
        const Alu sum = Sum(alu);
        const uint16_t e0 = Place(r1, m_b0, m_x0), e1 = Place(r2, m_b1, m_x1);
        uint32_t a, b;
        switch (sub) {
        case 0: case 1: a = ReadData(e0); b = ReadIo(e1); break;
        case 3: a = ReadData(e0); b = ReadData(e1 + 0x200u); break;
        case 4: a = ReadData(e0 + 0x200u); b = ReadData(e1); break;
        default: Unknown(op); return;
        }
        Step(r1, m_x0, m_i0);
        Step(r2, m_x1, m_i1);
        m_a = a;
        m_b = b;
        Early(sum);
        Late(sum);
        break;
    }
    case 0x07: { // mov
        const Alu sum = Sum(alu);
        const uint16_t e0 = Place(r1, m_b0, m_x0);
        const auto toData = [&](uint32_t r, uint32_t v, bool high) {
            const uint16_t e = static_cast<uint16_t>(Place(r, m_b1, m_x1) + (high ? 0x200 : 0));
            WriteData(e, v);
            Step(r, m_x1, m_i1);
        };
        const auto toIo = [&](uint32_t r, uint32_t v) {
            WriteIo(Place(r, m_b1, m_x1), v);
            Step(r, m_x1, m_i1);
        };
        switch (sub) {
        case 0: case 1: { const uint32_t v = ReadData(e0); Step(r1, m_x0, m_i0); Early(sum); toIo(r2, v); break; }
        case 2: { const uint32_t v = ReadIo(e0); Step(r1, m_x0, m_i0); Early(sum); toData(r2, v, false); break; }
        case 3: { const uint32_t v = ReadData(e0); Step(r1, m_x0, m_i0); Early(sum); toData(r2, v, true); break; }
        case 4: { const uint32_t v = ReadData(e0 + 0x200u); Step(r1, m_x0, m_i0); Early(sum); toData(r2, v, false); break; }
        case 5: { const uint32_t v = program[e0 & 0xFFF]; Step(r1, m_x0, m_i0); Early(sum); toData(r2, v, false); break; }
        case 7: {
            const uint16_t e1 = Place(r1, m_b1, m_x1);
            uint32_t v;
            switch (r2 >> 6) {
            case 0: case 1:
                v = ReadReg(r2);
                if (waiting) {
                    return;
                }
                Early(sum);
                if (r2 >> 6) {
                    toIo(r1, v);
                } else {
                    toData(r1, v, false);
                }
                break;
            case 2: v = ReadData(e1 + 0x200u); Step(r1, m_x1, m_i1); Early(sum); WriteReg(r2, v); break;
            case 3: v = ReadData(e1); Step(r1, m_x1, m_i1); Early(sum); WriteReg(r2, v); break;
            case 4: v = ReadIo(e1); Step(r1, m_x1, m_i1); Early(sum); WriteReg(r2, v); break;
            case 5: v = program[e0 & 0xFFF]; Step(r1, m_x0, m_i0); Early(sum); WriteReg(r2, v); break;
            case 6:
                v = ReadReg(r1);
                if (waiting) {
                    return;
                }
                Early(sum);
                WriteReg(r2, v);
                break;
            default: Early(sum); Unknown(op); break;
            }
            break;
        }
        default: Early(sum); Unknown(op); break;
        }
        Late(sum);
        break;
    }
    case 0x0D: // stm: the way it rounds
        if ((op >> 17 & 7) == 5) {
            m_m = static_cast<uint16_t>(op);
        } else {
            Unknown(op);
        }
        break;
    case 0x0E: { // lipl, lia, lib, lid
        const uint32_t v = Extend(op, 24);
        switch (op >> 24 & 3) {
        case 0: m_p = (m_p & 0xFF000000) | (op & 0xFFFFFF); break;
        case 1: m_a = v; break;
        case 2: m_b = v; break;
        default: m_d = v; break;
        }
        break;
    }
    case 0x0F: {
        const Alu sum = Sum(op >> 20 & 0x1F);
        switch (op >> 17 & 7) {
        case 0: // clr0
            if (op & 4) {
                m_a = 0;
            }
            if (op & 8) {
                m_b = 0;
            }
            if (op & 16) {
                m_d = 0;
            }
            break;
        case 1: case 3: break; // (clr1 and set: flags whose places are not known; 0800 lets interrupts in)
        case 2: {              // rep: the next one, so many times
            const uint32_t v = op & 0x8000 ? ReadReg(op) : op;
            if (!waiting) {
                m_r = static_cast<uint8_t>(v);
            }
            return;
        }
        default: Unknown(op); break;
        }
        Early(sum);
        break;
    }
    case 0x10: case 0x11: case 0x12: case 0x13: case 0x14: case 0x15: case 0x16: case 0x17:
    case 0x18: case 0x19: case 0x1A: case 0x1B: case 0x1C: case 0x1D: case 0x1E: case 0x1F: // ldi
        WriteReg(op >> 24, Extend(op, 24));
        break;
    case 0x2F: case 0x3F: { // branches
        const uint32_t cond = op >> 20 & 0x1F, kind = op >> 17 & 7;
        bool holds = false;
        switch (cond) {
        case 0x00: holds = m_flags & ZRD; break;
        case 0x01: holds = !(m_flags & SGD); break;
        case 0x02: holds = m_flags & (ZRD | SGD); break;
        case 0x0A: holds = m_gpio0; break;
        case 0x0B: case 0x0C: case 0x12: break; // (the other three lines: nothing on them here)
        case 0x10: holds = m_c0 != 1; break;
        case 0x11: holds = m_c1 != 1; break;
        case 0x16: holds = true; break;
        default: Unknown(op); break;
        }
        if (holds != static_cast<bool>(op & 0x40000000)) {
            const auto push = [&] {
                m_pcs[3] = m_pcs[2];
                m_pcs[2] = m_pcs[1];
                m_pcs[1] = m_pcs[0];
                m_pcs[0] = pc;
            };
            const auto target = [&] {
                if (op & 0x4000) {
                    return ReadReg(op);
                }
                const uint32_t v = ReadData(Place(op & 0x1FF, m_b0, m_x0));
                Step(op, m_x0, m_i0);
                return v;
            };
            switch (kind) {
            case 0: pc = static_cast<uint16_t>(op); break;
            case 1: case 3: {
                const uint32_t to = target();
                if (waiting) {
                    return;
                }
                if (kind == 3) {
                    push();
                }
                pc = static_cast<uint16_t>(to);
                break;
            }
            case 2: push(); pc = static_cast<uint16_t>(op); break;
            case 5:
                pc = m_pcs[0];
                m_pcs[0] = m_pcs[1];
                m_pcs[1] = m_pcs[2];
                m_pcs[2] = m_pcs[3];
                break;
            case 6: {
                const uint32_t v = ReadData(Place(op & 0x1FF, m_b0, m_x0));
                Step(op, m_x0, m_i0);
                WriteReg(op >> 9, v);
                break;
            }
            default: Unknown(op); break;
            }
        }
        if (kind < 2) { // (the loop counters go down whichever way it went)
            if (cond == 0x10 && m_c0 != 1) {
                m_c0--;
            } else if (cond == 0x11 && m_c1 != 1) {
                m_c1--;
            }
        }
        break;
    }
    default: Unknown(op); break;
    }
    if (m_r != 1) {
        pc = m_at;
        m_r--;
    }
}

} // namespace mare
