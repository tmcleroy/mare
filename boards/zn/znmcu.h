// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The ZN boards' small microcontroller (NEC 78081): on the PlayStation's controller port it answers with the DIP switches and
// the analog controls. Its program has never been dumped; what it does is as MAME's znmcu.cpp has it (BSD-3-Clause, smf).
#pragma once

#include <cstdint>

namespace mare::zn {

class ZnMcu {
public:
    uint8_t dips = 0x0F;           // S551, a 0 bit is on
    bool analog = false, trackball = false;

    // Returns true when the timer must be set (in 50 us)
    bool Select(bool high) {
        if (m_select == high) {
            return false;
        }
        m_select = high;
        if (high) {
            m_out = 1;
            return false;
        }
        m_bit = m_byte = 0;
        return true;
    }
    bool Selected() const {
        return !m_select;
    }
    // The clock line; true when the timer must be set for the next byte
    bool Clock(int level) {
        const bool falls = m_clock && !level;
        m_clock = level;
        if (!falls || m_select) {
            return false;
        }
        const uint8_t data = m_byte <= m_count && m_byte < 9 ? m_send[m_byte] : 0;
        m_out = data >> m_bit & 1;
        if (++m_bit < 8) {
            return false;
        }
        m_bit = 0;
        return m_byte++ < m_count;
    }
    // The timer: a byte is ready
    void Ready() {
        if (m_byte == 0) {
            m_count = analog ? 8 : trackball ? 6 : 1;
            m_send[0] = static_cast<uint8_t>(m_count << 4 | (dips & 15));
            for (int i = 1; i < 9; i++) {
                m_send[i] = analog ? 0xFF : 0;
            }
        }
    }
    int Out() const {
        return m_out;
    }

private:
    uint8_t m_send[9] = {};
    int m_bit = 0, m_byte = 0, m_count = 0, m_clock = 1, m_out = 1;
    bool m_select = true;
};

} // namespace mare::zn
