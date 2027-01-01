// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
//
// What the port keeps beside the board from frame to frame, right when frames are run again (rollback, run-ahead).
#pragma once

#include <cstdint>

namespace naomicomp::training {

// What was so before each of the last 16 frames, by the board's frame number: a frame after the last one run keeps
// what is so now; a frame run again (rollback goes back as many as 8, run-ahead as many as it ran) puts back what was so
// before its first run, and the frames after it are kept anew, as what they start from may now differ
template <class S> class FrameRing {
public:
    void Frame(uint64_t frame, S &now) {
        Slot &slot = m_slots[frame & 15];
        if (m_last != ~uint64_t{0} && frame <= m_last && slot.frame == frame) {
            now = slot.before;
        } else {
            slot.frame = frame;
            slot.before = now;
        }
        m_last = frame;
    }
    // What was so before this frame: null when it has not been run (it is what is so now)
    const S *Before(uint64_t frame) const {
        const Slot &slot = m_slots[frame & 15];
        return m_last != ~uint64_t{0} && slot.frame == frame ? &slot.before : nullptr;
    }
    // The frame begun last begins with this instead, each time it is run
    void Begins(const S &now) {
        m_slots[m_last & 15].before = now;
    }
    // This frame, run next, starts from this
    void StartFrom(uint64_t frame, const S &before) {
        for (Slot &slot : m_slots) {
            slot.frame = ~uint64_t{0};
        }
        m_slots[frame & 15].frame = frame;
        m_slots[frame & 15].before = before;
        m_last = frame;
    }

private:
    struct Slot {
        uint64_t frame = ~uint64_t{0};
        S before{};
    };
    Slot m_slots[16];
    uint64_t m_last = ~uint64_t{0};
};

} // namespace naomicomp::training
