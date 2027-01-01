// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE. From MAME's i960 (BSD-3-Clause): i960.h.
#include "one.h"
#include "sums.h"

#include "../../runtime/state.h"

#include <cstdio>
#include <limits>

namespace mare {

// ---- Running ----

void I960::Run(uint64_t until) {
    m_until = until;
    while (cycles < m_until) {
        if (m_waiting && !m_part) {
            TakeWaiting();
        }
        if (translated && !m_part) {
            translated(*this);
            if (cycles >= m_until) {
                break;
            }
        }
        stalled = false;
        const uint32_t at = ip, op = Fetch(at), extra = HasExtra(op) ? Fetch(at + 4) : 0;
        if (watch) {
            watch(watcher, *this, op, extra);
        }
        m_at = at;
        ip = at + 4;
        One(at, op, extra);
        interpreted++;
        if (stalled) {
            ip = at;
        }
    }
}

void I960::Reset() {
    memset(r, 0, sizeof r);
    memset(m_sets, 0, sizeof m_sets);
    sat = Read32(0);
    prcb = Read32(4);
    ip = Read32(12);
    pc = 0x001F2002;
    ac = 0;
    icr = 0xFF000000;
    m_waiting = false;
    m_depth = 0;
    m_part = 0;
    stalled = false;
    for (bool &l : m_line) {
        l = false;
    }
    r[FP] = Read32(prcb + 24);
    r[SP] = r[FP] + 64;
    Purge();
    m_pending = 0;
    m_last = kNoResult;
}

// ---- Time ----

void I960::Purge() {
    for (uint32_t &l : m_lines) {
        l = ~0u;
    }
    m_inLine = ~0u;
}

// Four words from memory into the instruction cache: the first is there at m_lineAt, each other its waits and a cycle later
void I960::Fill(uint32_t line) {
    const uint32_t at = line << 4;
    m_lineAt[line & 31] = Request(cycles, at, 4) - 3 * (1 + Waits(at));
    m_lines[line & 31] = line;
}

// An instruction in another line than the last one, or in a line that is still coming in. The next line is fetched ahead
void I960::FetchSlow(uint32_t at) {
    const uint32_t line = at >> 4;
    if (line != m_inLine) {
        m_inLine = line;
        if (m_lines[line & 31] != line) {
            Fill(line);
        }
        if (m_lines[(line + 1) & 31] != line + 1) {
            Fill(line + 1);
        }
        m_lineDone = m_lineAt[line & 31] + 3 * (1 + Waits(at));
    }
    cycles = std::max(cycles, m_lineAt[line & 31] + (at >> 2 & 3) * (1 + Waits(at)));
}

void I960::WaitFor(uint32_t registers) {
    for (uint32_t left = m_pending & registers; left; left &= left - 1) {
        cycles = std::max(cycles, m_there[std::countr_zero(left)]);
    }
    m_pending &= ~registers;
}

// ---- Memory the long way: the bus, addresses that are not a word's, words at the edge of two pieces ----

uint32_t I960::Read32Slow(uint32_t a) {
    if (a & 3) {
        return Read8(a) | Read8(a + 1) << 8 | Read8(a + 2) << 16 | Read8(a + 3) << 24;
    }
    return bus.ReadIo(a, ~0u);
}
uint32_t I960::Read16Slow(uint32_t a) {
    if (a & 1) {
        return Read8(a) | Read8(a + 1) << 8;
    }
    return bus.ReadIo(a & ~3u, 0xFFFFu << (a & 2) * 8) >> (a & 2) * 8 & 0xFFFF;
}
uint32_t I960::Read8Slow(uint32_t a) {
    return bus.ReadIo(a & ~3u, 0xFFu << (a & 3) * 8) >> (a & 3) * 8 & 0xFF;
}
void I960::Write32Slow(uint32_t a, uint32_t v) {
    if (a & 3) {
        for (unsigned i = 0; i < 4; i++) {
            Write8(a + i, v >> i * 8);
        }
        return;
    }
    bus.WriteIo(a, v, ~0u);
}
void I960::Write16Slow(uint32_t a, uint32_t v) {
    if (a & 1) {
        Write8(a, v);
        Write8(a + 1, v >> 8);
        return;
    }
    bus.WriteIo(a & ~3u, (v & 0xFFFF) << (a & 2) * 8, 0xFFFFu << (a & 2) * 8);
}
void I960::Write8Slow(uint32_t a, uint32_t v) {
    bus.WriteIo(a & ~3u, (v & 0xFF) << (a & 3) * 8, 0xFFu << (a & 3) * 8);
}
// (the words already moved before it had to wait are not moved again)
void I960::ManySlow(uint32_t a, uint32_t reg, unsigned count, bool store) {
    unsigned i = 0;
    if (m_part) {
        i = m_part;
        a = m_partAt;
        m_part = 0;
    }
    for (; i < count; i++) {
        if (store) {
            Write32(a, r[(reg + i) & 31]);
        } else {
            const uint32_t v = Read32(a);
            if (!stalled) {
                r[(reg + i) & 31] = v;
            }
        }
        if (stalled) {
            m_part = i;
            m_partAt = a;
            return;
        }
        if ((a & 0xFFFFC000) != fifo && (a & 0xFFFFC000) != timers) {
            a += 4;
        }
    }
}

// ---- Calls, returns, interrupts ----

void I960::Call(uint32_t to, unsigned type, uint32_t stack) {
    cycles += 9;
    r[RIP] = ip;
    if (m_depth == kSets) { // the oldest makes room
        MoveSet(m_setFrame[0]);
        for (uint32_t i = 0; i < 16; i++) {
            Write32(m_setFrame[0] + i * 4, m_sets[0][i]);
        }
        m_depth--;
        memmove(m_sets[0], m_sets[1], sizeof m_sets[0] * (kSets - 1));
        memmove(m_setFrame, m_setFrame + 1, sizeof m_setFrame[0] * (kSets - 1));
    }
    memcpy(m_sets[m_depth], r, 64);
    m_setFrame[m_depth++] = r[FP] & ~63u;
    ip = to;
    r[PFP] = (r[FP] & ~7u) | type;
    if (type == 7) {
        r[SP] = stack;
    }
    r[FP] = (r[SP] + 63) & ~63u;
    r[SP] = r[FP] + 64;
}

void I960::ReturnFrame() {
    r[FP] = r[PFP] & ~63u;
    if (m_depth) {
        memcpy(r, m_sets[--m_depth], 64);
    } else {
        MoveSet(r[FP]);
        for (uint32_t i = 0; i < 16; i++) {
            r[i] = Read32(r[FP] + i * 4);
        }
    }
    ip = r[RIP];
}

void I960::Return() {
    cycles += 7;
    if ((r[PFP] & 7) == 7) { // from an interrupt
        const uint32_t newPc = Read32(r[FP] - 16), newAc = Read32(r[FP] - 12);
        ReturnFrame();
        ac = newAc;
        pc = newPc;
        TakePending();
        if (m_waiting) {
            Stop();
        }
        return;
    }
    if (r[PFP] & 7) {
        Unknown(0x0A000000);
    }
    ReturnFrame();
}

void I960::Interrupt(unsigned vector, unsigned level) {
    WaitFor(~0u);
    const uint32_t table = Read32(prcb + 20), stack = Read32(prcb + 24);
    const uint32_t to = Read32(table + 36 + (vector - 8) * 4);
    const uint32_t from = pc & 0x2000 ? r[SP] : stack; // (one within another stays on the interrupts' stack)
    Call(to, 7, ((from + 63) & ~63u) + 64);
    Write32(r[FP] - 16, pc);
    Write32(r[FP] - 12, ac);
    Write32(r[FP] - 8, vector - 8);
    pc = (pc & ~0x001F0401u) | level << 16 | 0x2002;
}

void I960::TakeWaiting() {
    if ((pc >> 16 & 31) < m_level || m_level == 31) {
        Interrupt(m_vector, m_level);
        m_waiting = false;
    }
}

// The interrupts kept in memory because the processor was at a higher level when they came
void I960::TakePending() {
    const uint32_t table = Read32(prcb + 20), level = pc >> 16 & 31;
    uint32_t levels = Read32(table);
    for (int l = 31; l >= 0; l--) {
        if (!(levels >> l & 1) || (static_cast<uint32_t>(l) <= level && l != 31)) {
            continue;
        }
        const uint32_t at = table + 4 + static_cast<uint32_t>(l / 4) * 4, shift = static_cast<uint32_t>(l % 4) * 8;
        uint32_t vectors = Read32(at);
        const uint32_t mine = vectors >> shift & 0xFF;
        if (mine) {
            const uint32_t bit = 31u - static_cast<uint32_t>(std::countl_zero(mine)) + shift;
            vectors &= ~(1u << bit);
            Write32(at, vectors);
            if (!(vectors >> shift & 0xFF)) {
                Write32(table, levels & ~(1u << l));
            }
            Interrupt(bit + static_cast<uint32_t>(l / 4) * 32, static_cast<uint32_t>(l));
        } else {
            Write32(table, levels & ~(1u << l));
        }
        return;
    }
}

void I960::SetLine(unsigned line, bool on) {
    if (m_line[line] == on) {
        return;
    }
    m_line[line] = on;
    const uint32_t vector = icr >> line * 8 & 0xFF;
    if (!on || !vector) {
        return;
    }
    const uint32_t level = vector / 8;
    if (((pc >> 16 & 31) < level || level == 31) && !m_waiting) {
        m_waiting = true;
        m_vector = vector;
        m_level = level;
        Stop();
    } else {
        const uint32_t table = Read32(prcb + 20), at = table + 4 + vector / 32 * 4;
        Write32(table, Read32(table) | 1u << level);
        Write32(at, Read32(at) | 1u << vector % 32);
    }
}

// ---- The rest ----

void I960::Message(uint32_t at) {
    const uint32_t what = Read32(at), one = Read32(at + 4), two = Read32(at + 8), three = Read32(at + 12);
    switch (what >> 24) {
    case 0x41: TakePending(); break;
    case 0x80: Write32(one, sat); Write32(one + 4, prcb); break;
    case 0x89: Purge(); break;
    case 0x8F: break; // (breakpoints: there are none here)
    case 0x93: Purge(); sat = one; prcb = two; ip = three; break;
    default: Unknown(what); break;
    }
}

void I960::FlushRegisters() {
    for (int32_t s = 0; s < m_depth; s++) {
        MoveSet(m_setFrame[s]);
        for (uint32_t i = 0; i < 16; i++) {
            Write32(m_setFrame[s] + i * 4, m_sets[s][i]);
        }
    }
    m_depth = 0;
}

void I960::ModifyProcess(uint32_t mask, uint32_t reg) {
    cycles += 10;
    const uint32_t before = pc;
    pc = (pc & ~mask) | (r[reg] & mask);
    r[reg] = before;
    if ((before >> 16 & 31) > (pc >> 16 & 31)) {
        TakePending();
        if (m_waiting) {
            Stop();
        }
    }
}

void I960::Unknown(uint32_t op) {
    if (!unknownAt) {
        fprintf(stderr, "i960: %08X at %08X is not done here\n", op, m_at ? m_at : ip - 4);
    }
    unknown = op;
    unknownAt = ip - 4;
}

// (halves to the even one in mode 0, as Intel has it: 3-11)
double I960::RoundToInt(double v) const {
    switch (ac >> 30) {
    case 0: {
        const double down = std::floor(v), rest = v - down;
        return rest < 0.5 || (rest == 0.5 && std::fmod(down, 2.0) == 0.0) ? down : down + 1.0;
    }
    case 1: return std::floor(v);
    case 2: return std::ceil(v);
    default: return std::trunc(v);
    }
}
uint32_t I960::ToInt32(double v) {
    if (v >= 2147483648.0) {
        return 0x7FFFFFFF;
    }
    return v > -2147483649.0 ? static_cast<uint32_t>(static_cast<int32_t>(v)) : 0x80000000;
}

namespace {
int64_t ToInt64(double v) {
    return v >= 9223372036854775808.0 ? INT64_MAX : v >= -9223372036854775808.0 ? static_cast<int64_t>(v) : INT64_MIN;
}
// The 80-bit form in three registers: 64 bits of fraction, then the sign and 15 bits of exponent
void ToExtended(double v, uint32_t *w) {
    uint64_t bits;
    memcpy(&bits, &v, 8);
    uint64_t fraction = 0;
    uint32_t exponent = 0;
    if (std::isnan(v) || std::isinf(v)) {
        fraction = 1ull << 63 | (bits & 0xFFFFFFFFFFFFFull) << 11;
        exponent = 0x7FFF;
    } else if (v != 0.0) {
        int e;
        fraction = static_cast<uint64_t>(std::ldexp(std::frexp(std::fabs(v), &e), 64));
        exponent = static_cast<uint32_t>(e - 1 + 16383);
    }
    w[0] = static_cast<uint32_t>(fraction);
    w[1] = static_cast<uint32_t>(fraction >> 32);
    w[2] = static_cast<uint32_t>(bits >> 63) << 15 | exponent;
}
double FromExtended(const uint32_t *w) {
    const uint64_t fraction = w[0] | static_cast<uint64_t>(w[1]) << 32;
    const uint32_t exponent = w[2] & 0x7FFF;
    double v;
    if (exponent == 0x7FFF) {
        if (fraction << 1) {
            const uint64_t bits = 0x7FF8000000000000ull | (fraction & 0x7FFFFFFFFFFFFFFFull) >> 11;
            memcpy(&v, &bits, 8);
        } else {
            v = std::numeric_limits<double>::infinity();
        }
    } else {
        v = std::ldexp(static_cast<double>(fraction), static_cast<int>(exponent ? exponent : 1) - 16383 - 63);
    }
    return w[2] & 0x8000 ? -v : v;
}
} // namespace

void I960::Rare(uint32_t op) {
    const uint32_t sub = op >> 7 & 15;
    switch ((op >> 20 & 0xFF0) | sub) {
    case 0x600: { // synmov
        cycles += 6;
        const uint32_t to = Src1(op), v = Read32(Src2(op));
        if (to == 0xFF000004) {
            icr = v;
        } else {
            Write32(to, v);
        }
        Condition(2);
        return;
    }
    case 0x602: { // synmovq
        cycles += 12;
        const uint32_t to = Src1(op), from = Src2(op);
        if (to == 0xFF000010) {
            Message(from);
        } else {
            for (uint32_t i = 0; i < 16; i += 4) {
                Write32(to + i, Read32(from + i));
            }
        }
        Condition(2);
        return;
    }
    case 0x644: { // dmovt
        cycles += 7;
        const uint32_t a = Src1(op);
        Dst(op) = a;
        Condition((a & 0xFF) < 0x30 || (a & 0xFF) > 0x39 ? 2 : 0);
        return;
    }
    case 0x645: { // modac
        cycles += 10;
        const uint32_t mask = Src1(op), v = Src2(op);
        Dst(op) = ac;
        ac = (ac & ~mask) | (v & mask);
        return;
    }
    case 0x655: ModifyProcess(Src2(op), op >> 19 & 31); return; // modpc
    case 0x660: {                                               // calls
        const uint32_t to = Read32(Read32(sat + 152) + 48 + Src1(op) * 4);
        if (to & 3) {
            Unknown(op);
        }
        Call(to & ~3u, 0, r[SP]);
        return;
    }
    case 0x66D: FlushRegisters(); return; // flushreg
    case 0x671: {                         // ediv
        cycles += 40;
        const uint32_t a = Src1(op);
        const uint64_t b = op & 0x1000 ? op >> 14 & 31 : r[op >> 14 & 31] | static_cast<uint64_t>(r[((op >> 14) + 1) & 31]) << 32;
        const uint32_t rest = a ? static_cast<uint32_t>(b % a) : 0, whole = a ? static_cast<uint32_t>(b / a) : 0;
        Set64(op, rest | static_cast<uint64_t>(whole) << 32);
        return;
    }
    case 0x675: cycles += 44; SetL(op, static_cast<int32_t>(Src1(op))); return;                                       // cvtilr
    case 0x676: cycles += 30; SetL(op, std::ldexp(Src2L(op), static_cast<int32_t>(Src1(op)))); return;                // scalerl
    case 0x677: cycles += 28; SetF(op, std::ldexp(Src2F(op), static_cast<int32_t>(Src1(op)))); return;                // scaler
    case 0x680: cycles += 267; SetF(op, sums::Atan2(Src2F(op), Src1F(op))); return;                                    // atanr
    case 0x681: cycles += 400; SetF(op, Src2F(op) * sums::Log2(Src1F(op) + 1.0)); return;                              // logepr
    case 0x682: cycles += 438; SetF(op, Src2F(op) * sums::Log2(Src1F(op))); return;                                    // logr
    case 0x683: cycles += 67; SetF(op, std::fmod(Src2F(op), Src1F(op))); return;                                      // remr
    case 0x689: cycles += 300; SetF(op, sums::Exp2(Src1F(op)) - 1.0); return;                                          // expr
    case 0x68A: cycles += 37; SetF(op, std::logb(Src1F(op))); return;                                                 // logbnr
    case 0x68B: cycles += 69; SetF(op, RoundToInt(Src1F(op))); return;                                                // roundr
    case 0x68C: cycles += 406; SetF(op, sums::Sin(Src1F(op))); return;                                                 // sinr
    case 0x68D: cycles += 406; SetF(op, sums::Cos(Src1F(op))); return;                                                 // cosr
    case 0x68E: cycles += 293; SetF(op, sums::Tan(Src1F(op))); return;                                                 // tanr
    case 0x690: cycles += 350; SetL(op, sums::Atan2(Src2L(op), Src1L(op))); return;                                    // atanrl
    case 0x692: cycles += 438; SetL(op, Src2L(op) * sums::Log2(Src1L(op))); return;                                    // logrl
    case 0x698: cycles += 104; SetL(op, std::sqrt(Src1L(op))); return;                                                // sqrtrl
    case 0x699: cycles += 334; SetL(op, sums::Exp2(Src1L(op)) - 1.0); return;                                          // exprl
    case 0x69A: cycles += 37; SetL(op, std::logb(Src1L(op))); return;                                                 // logbnrl
    case 0x69B: cycles += 70; SetL(op, RoundToInt(Src1L(op))); return;                                                // roundrl
    case 0x69C: cycles += 441; SetL(op, sums::Sin(Src1L(op))); return;                                                 // sinrl
    case 0x69D: cycles += 441; SetL(op, sums::Cos(Src1L(op))); return;                                                 // cosrl
    case 0x69E: cycles += 323; SetL(op, sums::Tan(Src1L(op))); return;                                                 // tanrl
    case 0x6C1: cycles += 35; Set64(op, static_cast<uint64_t>(ToInt64(RoundToInt(Src1F(op))))); return;               // cvtril
    case 0x6C3: cycles += 44; Set64(op, static_cast<uint64_t>(ToInt64(Src1F(op)))); return;                           // cvtzril
    case 0x6E1: case 0x6E9: { // movre
        cycles += 8;
        uint32_t w[3];
        if (op & 0x800) {
            ToExtended(Literal(op & 31), w);
        } else {
            memcpy(w, &r[op & 28], 12);
            w[2] &= 0xFFFF;
        }
        if (op & 0x2000) {
            fp[op >> 19 & 3] = FromExtended(w);
        } else {
            memcpy(&r[op >> 19 & 28], w, 12);
        }
        return;
    }
    case 0x6E2: // cpysre
        cycles += 8;
        SetL(op, std::copysign(Src1L(op), Src2L(op)));
        return;
    default: Unknown(op); return;
    }
}

void I960::Serialize(Archive &ar) {
    ar.Mark(0x49393630);
    ar.Pod(r), ar.Pod(fp), ar.Pod(ip), ar.Pod(pc), ar.Pod(ac), ar.Pod(sat), ar.Pod(prcb), ar.Pod(icr), ar.Pod(cycles), ar.Pod(stalled);
    ar.Pod(m_sets), ar.Pod(m_setFrame), ar.Pod(m_depth), ar.Pod(m_waiting), ar.Pod(m_vector), ar.Pod(m_level), ar.Pod(m_line), ar.Pod(m_part), ar.Pod(m_partAt);
    ar.Pod(m_bus), ar.Pod(m_queue), ar.Pod(m_there), ar.Pod(m_began), ar.Pod(m_lineDone), ar.Pod(m_lineAt), ar.Pod(m_inLine), ar.Pod(m_lines);
    ar.Pod(m_next), ar.Pod(m_pending), ar.Pod(m_last);
}

} // namespace mare
