// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The PlayStation's Geometry Transformation Engine (coprocessor 2 of its R3000A): perspective transforms, lighting and
// depth cueing on 16-bit vectors, with every result saturated and every saturation noted in FLAG.
//
// The operations, their saturation and their times are as the psx-spx documentation describes them.
#pragma once

#include <cstdint>

namespace mare {

class Gte {
public:
    // The data and control registers as the CPU's mfc2/cfc2 and mtc2/ctc2 see them
    uint32_t ReadData(int reg) const;
    void WriteData(int reg, uint32_t value);
    uint32_t ReadControl(int reg) const;
    void WriteControl(int reg, uint32_t value);

    // Runs a command; the clocks it takes
    int Run(uint32_t command);

private:
    struct Vec {
        int32_t x, y, z;
    };

    int64_t Mac(int n, int64_t value);     // checks and wraps to 44 bits
    void SetMac(int n, int64_t value);     // checks, shifts, stores
    void SetIr(int n, int32_t value, bool lm);
    void MacToIr(bool lm);
    void SetMac0(int64_t value);
    void PushColour();
    void PushZ(int64_t mac3);
    void Multiply(const int16_t m[3][3], const Vec &v, const int32_t t[3], bool lm);
    void Transform(int v, bool last, bool lm);
    void Light(int v, bool lm);
    void Background(bool lm);
    void DepthCue(int64_t r, int64_t g, int64_t b, bool lm);
    void ColourTimesIr(int64_t out[3]) const;
    Vec V(int n) const {
        return {m_v[n][0], m_v[n][1], m_v[n][2]};
    }

    int16_t m_v[3][3] = {};  // V0..V2
    uint8_t m_rgbc[4] = {};
    uint16_t m_otz = 0;
    int16_t m_ir[4] = {};
    int16_t m_sx[3] = {}, m_sy[3] = {};
    uint16_t m_sz[4] = {};
    uint32_t m_rgb[3] = {};
    uint32_t m_res1 = 0;
    int32_t m_mac[4] = {};
    uint32_t m_lzcs = 0;

    int16_t m_rot[3][3] = {}, m_light[3][3] = {}, m_colour[3][3] = {};
    int32_t m_tr[3] = {}, m_back[3] = {}, m_far[3] = {};
    int32_t m_ofx = 0, m_ofy = 0, m_dqb = 0;
    uint16_t m_h = 0;
    int16_t m_dqa = 0, m_zsf3 = 0, m_zsf4 = 0;
    uint32_t m_flag = 0;
    int m_shift = 0;
};

} // namespace mare
