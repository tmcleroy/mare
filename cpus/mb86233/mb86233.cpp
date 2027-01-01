// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE. From MAME's mb86233 and model2 (BSD-3-Clause): mb86233.h.
#include "one.h"

#include "../../runtime/state.h"

#include <algorithm>
#include <cstdio>

namespace mare {

void Mb86233::Reset() {
    pc = 0;
    m_flags = ZRD;
    m_a = m_b = m_d = m_p = 0;
    m_b0 = m_b1 = m_x0 = m_x1 = m_i0 = m_i1 = m_sp = m_mask = 0;
    m_r = m_rpc = m_c0 = m_c1 = 1;
    m_sft = 0;
    m_vsmr = 7;
    m_m = 1;
    for (uint16_t &p : m_pcs) {
        p = 0;
    }
    waiting = false;
}

void Mb86233::Run(uint64_t until) {
    m_until = until;
    while (!waiting && time < m_until) {
        if (translated) {
            translated(*this);
            if (waiting || time >= m_until) {
                break;
            }
        }
        m_at = pc;
        const uint32_t op = program[pc & 0xFFF];
        if (watch) {
            watch(watcher, *this, op);
        }
        const uint64_t before = time;
        pc++;
        One(op);
        if (waiting) { // (it is not done: it begins again when the word is there)
            pc = m_at;
            time = before;
        } else {
            interpreted++;
        }
    }
}

uint32_t Mb86233::TakeWord() {
    uint32_t v = 0;
    if (!bus.Take(v)) {
        waiting = true;
    }
    return v;
}

// ---- What the board has on its I/O side: the tables, and the buffer RAM or a ROM where the bank says so ----

uint32_t Mb86233::ReadIo(uint16_t a) {
    if (m_bank & 0xC00000) {
        const uint32_t at = (m_bank & 0xFF0000) | a;
        return at & 0x800000 ? (dataRom ? dataRom[at & dataRomMask] : 0) : buffer[at & 0x7FFF];
    }
    switch (a) {
    case 0x20: case 0x21: case 0x22: case 0x23: { // sine; a quarter further, cosine
        const uint32_t angle = m_sincos + (a & 3) * 0x4000;
        uint32_t index = angle & 0x3FFF;
        if (angle & 0x4000) {
            index = std::min(0x4000 - index, 0x3FFFu);
        }
        return tables[index] ^ (angle & 0x8000 ? 0x80000000 : 0);
    }
    case 0x24: case 0x25: case 0x26: case 0x27: { // arctangent of 0 over 1, whose quotient is in 3
        const uint8_t shift = static_cast<uint8_t>(0x88 - (m_atan[3] >> 23));
        const bool s0 = m_atan[0] >> 31, s1 = m_atan[1] >> 31, s2 = m_gpio0;
        uint32_t index = shift <= 0x17 ? ((m_atan[3] & 0x7FFFFF) | 0x800000) >> shift : 0;
        if (index == 0x4000) {
            index = 0x3FFF;
        }
        uint32_t v = tables[(index | 0x4000) & 0xFFFF];
        if (s0 ^ s1 ^ s2) {
            v >>= 16;
        }
        if (s2) {
            v += 0x4000;
        }
        if (s2 ? s1 : s0) {
            v += 0x8000;
        }
        return v & 0xFFFF;
    }
    case 0x28: case 0x29: { // 1 / x
        const uint32_t v = tables[(m_inverse >> 9 & 0x3FFE) | (a & 1) | 0x8000];
        const uint32_t exponent = ((v >> 23) + 0x7F - (m_inverse >> 23 & 0xFF)) & 0xFF;
        return (v & 0x007FFFFF) | exponent << 23 | (a & 1 ? m_inverse & 0x80000000 : 0);
    }
    case 0x2A: case 0x2B: { // 1 / its root
        const uint32_t v = tables[(0x2000 ^ ((m_root >> 10 & 0x3FFE) | (a & 1))) | 0xC000];
        const uint32_t exponent = ((v >> 23) + 0x3F - (m_root >> 24 & 0x7F)) & 0xFF;
        return ((v & 0x807FFFFF) | exponent << 23) & (a & 1 ? ~0u : 0x7FFFFFFF);
    }
    default: return 0;
    }
}

void Mb86233::WriteIo(uint16_t a, uint32_t v) {
    if (m_bank & 0xC00000) {
        const uint32_t at = (m_bank & 0xFF0000) | a;
        if (at & 0x400000) {
            buffer[at & 0x7FFF] = v;
        }
        return;
    }
    switch (a) {
    case 0x20: case 0x21: case 0x22: case 0x23: m_sincos = v; break;
    case 0x24: case 0x25: case 0x26: case 0x27:
        m_atan[a & 3] = v;
        m_gpio0 = (m_atan[0] & 0x7FFFFFFF) <= (m_atan[1] & 0x7FFFFFFF);
        break;
    case 0x28: case 0x29: m_inverse = v; break;
    case 0x2A: case 0x2B: m_root = v; break;
    default: break;
    }
}

void Mb86233::Unknown(uint32_t op) {
    if (!unknown) {
        fprintf(stderr, "MB86234: %08X at %03X is not done here\n", op, m_at);
    }
    unknown = op;
    unknownAt = m_at;
}

void Mb86233::Serialize(Archive &ar) {
    ar.Mark(0x38363233);
    ar.Pod(time), ar.Pod(running), ar.Pod(waiting), ar.Pod(program), ar.Pod(data), ar.Pod(pc);
    ar.Pod(m_a), ar.Pod(m_b), ar.Pod(m_d), ar.Pod(m_p), ar.Pod(m_flags);
    ar.Pod(m_b0), ar.Pod(m_b1), ar.Pod(m_x0), ar.Pod(m_x1), ar.Pod(m_i0), ar.Pod(m_i1), ar.Pod(m_sp), ar.Pod(m_vsmr), ar.Pod(m_pcs), ar.Pod(m_mask), ar.Pod(m_m);
    ar.Pod(m_r), ar.Pod(m_rpc), ar.Pod(m_c0), ar.Pod(m_c1), ar.Pod(m_sft), ar.Pod(m_gpio0);
    ar.Pod(m_bank), ar.Pod(m_sincos), ar.Pod(m_inverse), ar.Pod(m_root), ar.Pod(m_atan);
}

} // namespace mare
