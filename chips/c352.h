// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Namco's C352: 32 voices of 8-bit sounds, plain or mu-law, at 88200 samples a second (its 25.4016 MHz clock over 288), each
// with a volume for four speakers. After MAME's c352 (BSD-3-Clause; R. Belmont, superctr).
#pragma once

#include <cstdint>

namespace mare {

class Archive;

class C352 {
public:
    const uint8_t *rom = nullptr;
    uint32_t romSize = 0;

    C352();
    void Reset();
    // By half words
    uint16_t Read(uint32_t offset) const;
    void Write(uint32_t offset, uint16_t data, uint16_t mask = 0xFFFF);
    // One sample: front left and right, then the rear's
    void Step(int32_t out[4]);
    void Serialize(Archive &ar);

private:
    // As the program sees them: volume (front, rear), pitch, flags, bank, start, end, loop
    enum { kFront, kRear, kPitch, kFlags, kBank, kStart, kEnd, kLoop };
    struct Voice {
        uint16_t reg[8];
        uint32_t at, step;
        int16_t now, last;
        uint8_t volume[4]; // (it goes to what was asked for one at a time)
        uint8_t pad[4];
    };
    void Next(Voice &v);

    Voice m_voice[32];
    int16_t m_law[256];
    uint16_t m_noise, m_control;
};

} // namespace mare
