// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#include "gte.h"

#include <algorithm>
#include <bit>

namespace mare {
namespace {

// FLAG's bits
constexpr uint32_t kIr0 = 1u << 12, kSy = 1u << 13, kSx = 1u << 14, kMac0Neg = 1u << 15, kMac0Pos = 1u << 16,
                   kDivide = 1u << 17, kSz = 1u << 18;
constexpr uint32_t ColourFlag(int n) { // (n: 0 red, 1 green, 2 blue)
    return 1u << (21 - n);
}
constexpr uint32_t IrFlag(int n) { // (n: 1..3)
    return 1u << (25 - n);
}

// H / SZ3 as the chip finds it: a table of 257 first guesses and two steps of Newton's method
uint32_t Divide(uint32_t h, uint32_t z, uint32_t &flag) {
    if (h >= z * 2) {
        flag |= kDivide;
        return 0x1FFFF;
    }
    const int shift = std::countl_zero(static_cast<uint16_t>(z));
    const uint64_t n = static_cast<uint64_t>(h) << shift;
    const uint32_t d = z << shift;
    const int32_t index = static_cast<int32_t>((d - 0x7FC0) >> 7);
    const int32_t guess = std::max(0, ((0x40000 / (index + 0x100) + 1) / 2) - 0x101);
    const int32_t u = guess + 0x101;
    const int32_t e = static_cast<int32_t>((0x2000080 - static_cast<int64_t>(d) * u) >> 8);
    const uint32_t r = static_cast<uint32_t>((0x80 + static_cast<int64_t>(e) * u) >> 8);
    return static_cast<uint32_t>(std::min<uint64_t>(0x1FFFF, (n * r + 0x8000) >> 16));
}

uint32_t Pair(int16_t lo, int16_t hi) {
    return static_cast<uint16_t>(lo) | static_cast<uint32_t>(static_cast<uint16_t>(hi)) << 16;
}

int CommandClocks(uint32_t op) {
    switch (op) {
    case 0x01: return 15;
    case 0x30: return 23;
    case 0x06: case 0x12: case 0x29: case 0x10: case 0x11: return 8;
    case 0x2D: case 0x28: case 0x3D: case 0x3E: return 5;
    case 0x2E: case 0x0C: return 6;
    case 0x1E: return 14;
    case 0x20: return 30;
    case 0x1B: case 0x2A: return 17;
    case 0x3F: return 39;
    case 0x13: return 19;
    case 0x16: return 44;
    case 0x1C: return 11;
    case 0x14: return 13;
    default: return 1;
    }
}

} // namespace

int64_t Gte::Mac(int n, int64_t value) {
    if (value > 0x7FFFFFFFFFF) {
        m_flag |= 1u << (31 - n);
    } else if (value < -0x80000000000) {
        m_flag |= 1u << (28 - n);
    }
    return static_cast<int64_t>(static_cast<uint64_t>(value) << 20) >> 20;
}

void Gte::SetMac(int n, int64_t value) {
    m_mac[n] = static_cast<int32_t>(Mac(n, value) >> m_shift);
}

void Gte::SetIr(int n, int32_t value, bool lm) {
    const int32_t low = lm ? 0 : -0x8000;
    if (value < low || value > 0x7FFF) {
        m_flag |= IrFlag(n);
        value = std::clamp(value, low, 0x7FFF);
    }
    m_ir[n] = static_cast<int16_t>(value);
}

void Gte::MacToIr(bool lm) {
    for (int n = 1; n <= 3; n++) {
        SetIr(n, m_mac[n], lm);
    }
}

void Gte::SetMac0(int64_t value) {
    if (value > 0x7FFFFFFF) {
        m_flag |= kMac0Pos;
    } else if (value < -0x80000000LL) {
        m_flag |= kMac0Neg;
    }
    m_mac[0] = static_cast<int32_t>(value);
}

void Gte::PushColour() {
    uint32_t colour = static_cast<uint32_t>(m_rgbc[3]) << 24;
    for (int n = 0; n < 3; n++) {
        int32_t c = m_mac[n + 1] >> 4;
        if (c < 0 || c > 0xFF) {
            m_flag |= ColourFlag(n);
            c = std::clamp(c, 0, 0xFF);
        }
        colour |= static_cast<uint32_t>(c) << (n * 8);
    }
    m_rgb[0] = m_rgb[1];
    m_rgb[1] = m_rgb[2];
    m_rgb[2] = colour;
}

void Gte::PushZ(int64_t mac3) {
    int64_t z = mac3 >> 12;
    if (z < 0 || z > 0xFFFF) {
        m_flag |= kSz;
        z = std::clamp<int64_t>(z, 0, 0xFFFF);
    }
    m_sz[0] = m_sz[1];
    m_sz[1] = m_sz[2];
    m_sz[2] = m_sz[3];
    m_sz[3] = static_cast<uint16_t>(z);
}

// MAC1..3 = t * 1000h + m * v, and IR1..3 from them. Each addition is checked, as in the chip.
void Gte::Multiply(const int16_t m[3][3], const Vec &v, const int32_t t[3], bool lm) {
    for (int n = 0; n < 3; n++) {
        int64_t sum = Mac(n + 1, (static_cast<int64_t>(t ? t[n] : 0) << 12) + static_cast<int64_t>(m[n][0]) * v.x);
        sum = Mac(n + 1, sum + static_cast<int64_t>(m[n][1]) * v.y);
        SetMac(n + 1, sum + static_cast<int64_t>(m[n][2]) * v.z);
    }
    MacToIr(lm);
}

void Gte::Transform(int v, bool last, bool lm) {
    const Vec p = V(v);
    int64_t z = 0;
    for (int n = 0; n < 3; n++) {
        int64_t sum = Mac(n + 1, (static_cast<int64_t>(m_tr[n]) << 12) + static_cast<int64_t>(m_rot[n][0]) * p.x);
        sum = Mac(n + 1, sum + static_cast<int64_t>(m_rot[n][1]) * p.y);
        sum = Mac(n + 1, sum + static_cast<int64_t>(m_rot[n][2]) * p.z);
        m_mac[n + 1] = static_cast<int32_t>(sum >> m_shift);
        z = sum;
    }
    SetIr(1, m_mac[1], lm);
    SetIr(2, m_mac[2], lm);
    // IR3 is limited as usual, but its flag is told from MAC3 shifted by 12 whatever the command's shift
    const int32_t shifted = static_cast<int32_t>(z >> 12);
    if (shifted < -0x8000 || shifted > 0x7FFF) {
        m_flag |= IrFlag(3);
    }
    m_ir[3] = static_cast<int16_t>(std::clamp(m_mac[3], lm ? 0 : -0x8000, 0x7FFF));
    PushZ(z);

    const int64_t scale = Divide(m_h, m_sz[3], m_flag);
    auto screen = [&](int64_t value, uint32_t bit) {
        SetMac0(value);
        const int64_t s = value >> 16;
        if (s < -0x400 || s > 0x3FF) {
            m_flag |= bit;
        }
        return static_cast<int16_t>(std::clamp<int64_t>(s, -0x400, 0x3FF));
    };
    const int16_t x = screen(scale * m_ir[1] + m_ofx, kSx);
    const int16_t y = screen(scale * m_ir[2] + m_ofy, kSy);
    m_sx[0] = m_sx[1];
    m_sy[0] = m_sy[1];
    m_sx[1] = m_sx[2];
    m_sy[1] = m_sy[2];
    m_sx[2] = x;
    m_sy[2] = y;
    if (last) {
        const int64_t depth = scale * m_dqa + m_dqb;
        SetMac0(depth);
        const int64_t ir0 = depth >> 12;
        if (ir0 < 0 || ir0 > 0x1000) {
            m_flag |= kIr0;
        }
        m_ir[0] = static_cast<int16_t>(std::clamp<int64_t>(ir0, 0, 0x1000));
    }
}

void Gte::Light(int v, bool lm) {
    Multiply(m_light, V(v), nullptr, lm);
    Background(lm);
}

void Gte::Background(bool lm) {
    Multiply(m_colour, {m_ir[1], m_ir[2], m_ir[3]}, m_back, lm);
}

void Gte::ColourTimesIr(int64_t out[3]) const {
    for (int n = 0; n < 3; n++) {
        out[n] = static_cast<int64_t>(m_rgbc[n] << 4) * m_ir[n + 1];
    }
}

// The colour given (before the shift) moved towards the far colour by IR0
void Gte::DepthCue(int64_t r, int64_t g, int64_t b, bool lm) {
    const int64_t in[3] = {r, g, b};
    for (int n = 0; n < 3; n++) {
        SetMac(n + 1, (static_cast<int64_t>(m_far[n]) << 12) - in[n]);
        SetIr(n + 1, m_mac[n + 1], false);
    }
    for (int n = 0; n < 3; n++) {
        SetMac(n + 1, in[n] + static_cast<int64_t>(m_ir[0]) * m_ir[n + 1]);
    }
    MacToIr(lm);
    PushColour();
}

int Gte::Run(uint32_t command) {
    const uint32_t op = command & 0x3F;
    const bool lm = (command >> 10) & 1;
    m_shift = (command >> 19) & 1 ? 12 : 0;
    m_flag = 0;
    int64_t c[3];
    // The end of the NCC commands: the lit colour times the vertex's own
    auto colour = [&] {
        ColourTimesIr(c);
        for (int n = 0; n < 3; n++) {
            SetMac(n + 1, c[n]);
        }
        MacToIr(lm);
        PushColour();
    };
    auto cue = [&] {
        ColourTimesIr(c);
        DepthCue(c[0], c[1], c[2], lm);
    };

    switch (op) {
    case 0x01: // RTPS
        Transform(0, true, lm);
        break;
    case 0x30: // RTPT
        Transform(0, false, lm);
        Transform(1, false, lm);
        Transform(2, true, lm);
        break;
    case 0x06: // NCLIP
        SetMac0(static_cast<int64_t>(m_sx[0]) * (m_sy[1] - m_sy[2]) + static_cast<int64_t>(m_sx[1]) * (m_sy[2] - m_sy[0]) +
                static_cast<int64_t>(m_sx[2]) * (m_sy[0] - m_sy[1]));
        break;
    case 0x2D:   // AVSZ3
    case 0x2E: { // AVSZ4
        const int64_t sum = op == 0x2D ? static_cast<int64_t>(m_zsf3) * (m_sz[1] + m_sz[2] + m_sz[3])
                                       : static_cast<int64_t>(m_zsf4) * (m_sz[0] + m_sz[1] + m_sz[2] + m_sz[3]);
        SetMac0(sum);
        const int64_t z = sum >> 12;
        if (z < 0 || z > 0xFFFF) {
            m_flag |= kSz;
        }
        m_otz = static_cast<uint16_t>(std::clamp<int64_t>(z, 0, 0xFFFF));
        break;
    }
    case 0x12: { // MVMVA
        const int which = (command >> 17) & 3, vector = (command >> 15) & 3, add = (command >> 13) & 3;
        const Vec v = vector < 3 ? V(vector) : Vec{m_ir[1], m_ir[2], m_ir[3]};
        int16_t odd[3][3];
        const int16_t(*m)[3] = which == 0 ? m_rot : which == 1 ? m_light : m_colour;
        if (which == 3) { // (no such matrix: the chip reads these)
            const int16_t r = static_cast<int16_t>(m_rgbc[0] << 4);
            const int16_t rows[3][3] = {{static_cast<int16_t>(-r), r, m_ir[0]},
                                        {m_rot[0][2], m_rot[0][2], m_rot[0][2]},
                                        {m_rot[1][1], m_rot[1][1], m_rot[1][1]}};
            std::copy(&rows[0][0], &rows[0][0] + 9, &odd[0][0]);
            m = odd;
        }
        if (add == 2) { // (the far colour: the chip's fault loses the first column's sum, and keeps its flags)
            for (int n = 0; n < 3; n++) {
                const int64_t first = Mac(n + 1, (static_cast<int64_t>(m_far[n]) << 12) + static_cast<int64_t>(m[n][0]) * v.x);
                SetIr(n + 1, static_cast<int32_t>(first >> m_shift), false);
                const int64_t sum = Mac(n + 1, static_cast<int64_t>(m[n][1]) * v.y);
                SetMac(n + 1, sum + static_cast<int64_t>(m[n][2]) * v.z);
            }
            MacToIr(lm);
        } else {
            Multiply(m, v, add == 0 ? m_tr : add == 1 ? m_back : nullptr, lm);
        }
        break;
    }
    case 0x28: // SQR
        for (int n = 1; n <= 3; n++) {
            SetMac(n, static_cast<int64_t>(m_ir[n]) * m_ir[n]);
        }
        MacToIr(lm);
        break;
    case 0x0C: { // OP
        const int64_t d1 = m_rot[0][0], d2 = m_rot[1][1], d3 = m_rot[2][2], a = m_ir[1], b = m_ir[2], e = m_ir[3];
        SetMac(1, e * d2 - b * d3);
        SetMac(2, a * d3 - e * d1);
        SetMac(3, b * d1 - a * d2);
        MacToIr(lm);
        break;
    }
    case 0x1E: // NCS
        Light(0, lm);
        PushColour();
        break;
    case 0x20: // NCT
        for (int v = 0; v < 3; v++) {
            Light(v, lm);
            PushColour();
        }
        break;
    case 0x1B: // NCCS
        Light(0, lm);
        colour();
        break;
    case 0x3F: // NCCT
        for (int v = 0; v < 3; v++) {
            Light(v, lm);
            colour();
        }
        break;
    case 0x13: // NCDS
        Light(0, lm);
        cue();
        break;
    case 0x16: // NCDT
        for (int v = 0; v < 3; v++) {
            Light(v, lm);
            cue();
        }
        break;
    case 0x1C: // CC
        Background(lm);
        colour();
        break;
    case 0x14: // CDP
        Background(lm);
        cue();
        break;
    case 0x29: // DCPL
        cue();
        break;
    case 0x10: // DPCS
        DepthCue(m_rgbc[0] << 16, m_rgbc[1] << 16, m_rgbc[2] << 16, lm);
        break;
    case 0x2A: // DPCT
        for (int v = 0; v < 3; v++) {
            const uint32_t rgb = m_rgb[0];
            DepthCue((rgb & 0xFF) << 16, (rgb >> 8 & 0xFF) << 16, (rgb >> 16 & 0xFF) << 16, lm);
        }
        break;
    case 0x11: // INTPL
        DepthCue(static_cast<int64_t>(m_ir[1]) << 12, static_cast<int64_t>(m_ir[2]) << 12, static_cast<int64_t>(m_ir[3]) << 12, lm);
        break;
    case 0x3D: // GPF
    case 0x3E: // GPL
        for (int n = 1; n <= 3; n++) {
            const int64_t base = op == 0x3E ? static_cast<int64_t>(m_mac[n]) << m_shift : 0;
            SetMac(n, base + static_cast<int64_t>(m_ir[0]) * m_ir[n]);
        }
        MacToIr(lm);
        PushColour();
        break;
    default:
        break;
    }
    if (m_flag & 0x7F87E000) {
        m_flag |= 0x80000000;
    }
    return CommandClocks(op);
}

uint32_t Gte::ReadData(int reg) const {
    switch (reg) {
    case 0: case 2: case 4:
        return Pair(m_v[reg / 2][0], m_v[reg / 2][1]);
    case 1: case 3: case 5:
        return static_cast<uint32_t>(static_cast<int32_t>(m_v[reg / 2][2]));
    case 6:
        return m_rgbc[0] | m_rgbc[1] << 8 | m_rgbc[2] << 16 | static_cast<uint32_t>(m_rgbc[3]) << 24;
    case 7:
        return m_otz;
    case 8: case 9: case 10: case 11:
        return static_cast<uint32_t>(static_cast<int32_t>(m_ir[reg - 8]));
    case 12: case 13: case 14:
        return Pair(m_sx[reg - 12], m_sy[reg - 12]);
    case 15:
        return Pair(m_sx[2], m_sy[2]);
    case 16: case 17: case 18: case 19:
        return m_sz[reg - 16];
    case 20: case 21: case 22:
        return m_rgb[reg - 20];
    case 23:
        return m_res1;
    case 24: case 25: case 26: case 27:
        return static_cast<uint32_t>(m_mac[reg - 24]);
    case 28: case 29: {
        uint32_t value = 0;
        for (int n = 0; n < 3; n++) {
            value |= static_cast<uint32_t>(std::clamp(m_ir[n + 1] >> 7, 0, 0x1F)) << (n * 5);
        }
        return value;
    }
    case 30:
        return m_lzcs;
    default:
        return static_cast<uint32_t>(std::countl_zero(m_lzcs & 0x80000000 ? ~m_lzcs : m_lzcs));
    }
}

void Gte::WriteData(int reg, uint32_t value) {
    const int16_t lo = static_cast<int16_t>(value), hi = static_cast<int16_t>(value >> 16);
    switch (reg) {
    case 0: case 2: case 4:
        m_v[reg / 2][0] = lo;
        m_v[reg / 2][1] = hi;
        break;
    case 1: case 3: case 5:
        m_v[reg / 2][2] = lo;
        break;
    case 6:
        for (int n = 0; n < 4; n++) {
            m_rgbc[n] = static_cast<uint8_t>(value >> (n * 8));
        }
        break;
    case 7:
        m_otz = static_cast<uint16_t>(value);
        break;
    case 8: case 9: case 10: case 11:
        m_ir[reg - 8] = lo;
        break;
    case 12: case 13: case 14:
        m_sx[reg - 12] = lo;
        m_sy[reg - 12] = hi;
        break;
    case 15: // (a write here moves the queue)
        m_sx[0] = m_sx[1];
        m_sy[0] = m_sy[1];
        m_sx[1] = m_sx[2];
        m_sy[1] = m_sy[2];
        m_sx[2] = lo;
        m_sy[2] = hi;
        break;
    case 16: case 17: case 18: case 19:
        m_sz[reg - 16] = static_cast<uint16_t>(value);
        break;
    case 20: case 21: case 22:
        m_rgb[reg - 20] = value;
        break;
    case 23:
        m_res1 = value;
        break;
    case 24: case 25: case 26: case 27:
        m_mac[reg - 24] = static_cast<int32_t>(value);
        break;
    case 28:
        for (int n = 0; n < 3; n++) {
            m_ir[n + 1] = static_cast<int16_t>((value >> (n * 5) & 0x1F) << 7);
        }
        break;
    case 30:
        m_lzcs = value;
        break;
    default:
        break;
    }
}

namespace {
uint32_t ReadMatrix(const int16_t m[3][3], int reg) {
    const int16_t *p = &m[0][0];
    return reg == 4 ? static_cast<uint32_t>(static_cast<int32_t>(p[8])) : Pair(p[reg * 2], p[reg * 2 + 1]);
}
void WriteMatrix(int16_t m[3][3], int reg, uint32_t value) {
    int16_t *p = &m[0][0];
    p[reg * 2] = static_cast<int16_t>(value);
    if (reg < 4) {
        p[reg * 2 + 1] = static_cast<int16_t>(value >> 16);
    }
}
} // namespace

uint32_t Gte::ReadControl(int reg) const {
    if (reg < 24) {
        const int group = reg / 8, n = reg % 8;
        if (n < 5) {
            return ReadMatrix(group == 0 ? m_rot : group == 1 ? m_light : m_colour, n);
        }
        return static_cast<uint32_t>((group == 0 ? m_tr : group == 1 ? m_back : m_far)[n - 5]);
    }
    switch (reg) {
    case 24: return static_cast<uint32_t>(m_ofx);
    case 25: return static_cast<uint32_t>(m_ofy);
    case 26: return static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(m_h))); // (read back signed, as the chip does)
    case 27: return static_cast<uint32_t>(static_cast<int32_t>(m_dqa));
    case 28: return static_cast<uint32_t>(m_dqb);
    case 29: return static_cast<uint32_t>(static_cast<int32_t>(m_zsf3));
    case 30: return static_cast<uint32_t>(static_cast<int32_t>(m_zsf4));
    default: return m_flag;
    }
}

void Gte::WriteControl(int reg, uint32_t value) {
    if (reg < 24) {
        const int group = reg / 8, n = reg % 8;
        if (n < 5) {
            WriteMatrix(group == 0 ? m_rot : group == 1 ? m_light : m_colour, n, value);
        } else {
            (group == 0 ? m_tr : group == 1 ? m_back : m_far)[n - 5] = static_cast<int32_t>(value);
        }
        return;
    }
    switch (reg) {
    case 24: m_ofx = static_cast<int32_t>(value); break;
    case 25: m_ofy = static_cast<int32_t>(value); break;
    case 26: m_h = static_cast<uint16_t>(value); break;
    case 27: m_dqa = static_cast<int16_t>(value); break;
    case 28: m_dqb = static_cast<int32_t>(value); break;
    case 29: m_zsf3 = static_cast<int16_t>(value); break;
    case 30: m_zsf4 = static_cast<int16_t>(value); break;
    default:
        m_flag = value & 0x7FFFF000;
        if (m_flag & 0x7F87E000) {
            m_flag |= 0x80000000;
        }
        break;
    }
}

} // namespace mare
