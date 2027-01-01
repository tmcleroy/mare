// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The CAT702: the security chip of Sony's ZN boards. A serial latch with an 8-bit state: each clock gives out a bit of the
// state, and a 0 coming in puts the state through a table that is the chip's own (8 bytes, in the ROM set).
// How it works was found by the MAME project (cat702.cpp, BSD-3-Clause, smf): see THIRD_PARTY_NOTICES.md.
#pragma once

#include <cstdint>
#include <cstring>

namespace mare {

class Cat702 {
public:
    void SetKey(const uint8_t key[8]) {
        // The table for bit 0 is the key; the other seven follow from it
        memcpy(m_box[0], key, 8);
        for (int n = 1; n < 8; n++) {
            for (int bit = 0; bit < 7; bit++) {
                m_box[n][bit] = Shift(m_box[n - 1][(bit - 1) & 7]);
            }
            m_box[n][7] = Shift(m_box[n - 1][6]) ^ m_box[n][0];
        }
    }
    void Select(bool high) {
        if (m_select != high) {
            if (!high) {
                m_state = 0xFC;
                m_bit = 0;
            } else {
                m_out = 1;
            }
            m_select = high;
        }
    }
    void DataIn(int bit) {
        m_in = bit;
    }
    void Clock(int level) {
        if (!m_select && m_clock != level) {
            if (!level) {
                if (m_bit == 0) {
                    static constexpr uint8_t kStart[8] = {0xFF, 0xFE, 0xFC, 0xF8, 0xF0, 0xE0, 0xC0, 0x7F};
                    Apply(kStart);
                }
                m_out = m_state >> m_bit & 1;
            } else {
                if (!m_in) {
                    Apply(m_box[m_bit]);
                }
                m_bit = (m_bit + 1) & 7;
            }
        }
        m_clock = level;
    }
    int Out() const {
        return m_out;
    }
    // (not the key: a save state holds nothing of the game's)
    template <typename Ar>
    void Serialize(Ar &ar) {
        ar.Pod(m_state);
        ar.Pod(m_bit);
        ar.Pod(m_clock);
        ar.Pod(m_in);
        ar.Pod(m_out);
        ar.Pod(m_select);
    }

private:
    static uint8_t Shift(uint8_t v) {
        return static_cast<uint8_t>(v << 1 | ((v >> 7 ^ v >> 6) & 1));
    }
    void Apply(const uint8_t box[8]) {
        uint8_t r = 0;
        for (int i = 0; i < 8; i++) {
            if (m_state >> i & 1) {
                r ^= box[i];
            }
        }
        m_state = r;
    }
    uint8_t m_box[8][8] = {};
    uint8_t m_state = 0;
    int m_bit = 0, m_clock = 1, m_in = 1, m_out = 1;
    bool m_select = true;
};

} // namespace mare
