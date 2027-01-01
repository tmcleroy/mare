// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// Whether a machine keeps up with what a choice named Automatic has it do, by its last 20 seconds of frames. What the player chose is
// never changed for them.
//
// It takes seconds, not minutes. A frame counts where it is late and would not be without what can be given up. It is too slow when
//   - 6 of the last 3 seconds' frames are, in four of its half seconds: a scene loading is late in two or three, or
//   - 15 of the last 20 seconds' are, in eight of its half seconds, or
//   - three frames in four of the last 4 seconds are late, whatever for (a loading screen is shorter).
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace mare {

// Whether a machine keeps up, by its last 20 seconds of frames
class KeepsUp {
public:
    static constexpr int kSkipped = 60, kShort = 180, kShortLate = 6, kShortSpread = 4, kLong = 1200, kLongLate = 15, kLongSpread = 8, kQuick = 240, kQuickLate = kQuick * 3 / 4;

    void Forget() { *this = KeepsUp(); }
    // One more frame: late, and whether it would not have been. True: this machine doesn't keep up
    bool Frame(bool late, bool byIt) {
        m_last[static_cast<size_t>(m_seen++ % kLong)] = byIt ? kLateByIt : late ? kLateAnyway : kInTime;
        if (m_seen <= kSkipped || !late) {
            return false;
        }
        const Count four = Last(kQuick), three = Last(kShort), twenty = Last(kLong);
        for (const auto &[is, count] : {std::pair{four.by + four.anyway >= kQuickLate, four},
                                        std::pair{three.by >= kShortLate && three.spread >= kShortSpread, three},
                                        std::pair{twenty.by >= kLongLate && twenty.spread >= kLongSpread, twenty}}) {
            if (is) {
                m_byIt = count.by > count.anyway;
                return true;
            }
        }
        return false;
    }
    // Of the last true: whether it was mostly what can be given up
    bool ByIt() const { return m_byIt; }
    // How many of the last `frames` were late, whatever for (of fewer counted yet: as many as that would be of so many)
    int Late(int frames) const {
        const Count count = Last(frames);
        const int counted = std::min(m_seen - kSkipped, frames);
        return counted > 0 ? (count.by + count.anyway) * frames / counted : 0;
    }

private:
    enum Was : uint8_t { kInTime, kLateByIt, kLateAnyway };
    struct Count {
        int by = 0, anyway = 0, spread = 0; // (spread: in how many of its half seconds)
    };
    Count Last(int frames) const {
        Count count;
        for (int i = 0, half = -1; i < std::min(m_seen - kSkipped, frames); i++) {
            const Was was = m_last[static_cast<size_t>((m_seen - 1 - i) % kLong)];
            count.by += was == kLateByIt;
            count.anyway += was == kLateAnyway;
            if (was == kLateByIt && i / 30 != half) {
                half = i / 30;
                count.spread++;
            }
        }
        return count;
    }
    std::array<Was, static_cast<size_t>(kLong)> m_last{};
    int m_seen = 0;
    bool m_byIt = false;
};

} // namespace mare
