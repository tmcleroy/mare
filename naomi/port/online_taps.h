// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 cps2recomp contributors; Tommy McLeroy. Part of naomicomp; from cps2recomp's port/online_pad_queue.h.
//
// Short taps kept while an online match waits for the other player ("Input during network waits"): the controls are looked
// at far more often than the game takes them, and a button pressed and let go in between would never have been. Each change
// seen waits its turn, one for each frame that runs, in order. What a rollback runs again has the controls its frames had
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace port {

class OnlineTaps {
public:
    static constexpr size_t kMost = 4;
    static constexpr uint64_t kOldestMs = 100;

    // What is held now, at `now` ms: what the next frame is to have
    uint16_t Look(uint16_t held, uint64_t now) {
        m_latest = held;
        const bool changed = held != (m_count ? m_waiting[m_count - 1].held : m_taken);
        if ((m_count && now - m_waiting[0].when >= kOldestMs) || (changed && m_count == kMost)) {
            m_count = 0; // (a long wait, or too much in it: play goes on from what is held as it ends)
            m_asHeld = true;
        }
        if (changed && !m_asHeld) {
            m_waiting[m_count++] = {held, now};
        }
        return m_count ? m_waiting[0].held : m_latest;
    }
    // The next frame's controls are not what is held now
    bool Late() const {
        return m_count && m_waiting[0].held != m_latest;
    }
    // A frame ran with what Look gave
    void Taken() {
        m_taken = m_count ? m_waiting[0].held : m_latest;
        if (m_count) {
            for (size_t i = 1; i < m_count; i++) {
                m_waiting[i - 1] = m_waiting[i];
            }
            m_count--;
        }
        m_asHeld = false;
    }
    void Clear() {
        *this = {};
    }

private:
    struct Change {
        uint16_t held = 0;
        uint64_t when = 0;
    };
    std::array<Change, kMost> m_waiting{};
    size_t m_count = 0;
    uint16_t m_latest = 0, m_taken = 0;
    bool m_asHeld = false;
};

} // namespace port
