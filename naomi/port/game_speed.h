// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// The game's own speed, as the Speed graph and the Speed readout show it: the share of the last 60 frames shown that had
// a new picture from the board. A stretch with no new picture counts as slow only once it ends, and only if it was half
// a second (kStill frames) or less: a slowdown or a hitch. A longer one is a still picture (a loading screen, a title
// waiting), not a slowdown, and so is the stretch still going on now until it ends. A game that always draws fewer
// pictures than the screen's 60 a second (game.cfg's picture_rate, measured in play: 30 draws every other frame) has
// that gap between its pictures at full speed: only the frames past it are slow. Used by port/main.cpp and the front
// end's frontend/main.cpp (the same rule in both programs).
#pragma once

#include <cstddef>
#include <cstdint>

namespace port {

class GameSpeed {
  public:
    static constexpr int kFrames = 60;
    static constexpr int kStill = 30;

    // The pictures a second the game draws at full speed (game.cfg's picture_rate; 60 if it says none)
    void SetRate(int picturesPerSecond) {
        m_gap = picturesPerSecond > 0 && picturesPerSecond < kFrames ? kFrames / picturesPerSecond - 1 : 0;
    }
    // Each frame shown: whether it had a new picture
    void Frame(bool fresh) {
        m_rawCount += (fresh ? 0 : 1) - m_raw[m_at];
        m_raw[m_at] = fresh ? 0 : 1;
        m_seen = m_seen || fresh;
        if (!fresh) {
            m_run++;
            Put(0);
            return;
        }
        if (m_run > m_gap && m_run <= kStill) { // (a stretch that ended this soon: slow after all, past the usual gap)
            for (int k = 1; k <= m_run - m_gap && k < kFrames; k++) {
                uint8_t &slow = m_slow[(m_at + kFrames - k) % kFrames];
                m_count += 1 - slow;
                slow = 1;
            }
        }
        m_run = 0;
        Put(0);
    }
    // In percent: 100 at full speed
    // -1 until the game has shown a new picture: one that never turns the page the way the board sees it (DOA++,
    // Ehrgeiz) would always read as a still, 100%, and a speed that never drops is worse than none
    int Percent() const {
        if (!m_seen) {
            return -1;
        }
        return (kFrames - m_count) * 100 / kFrames;
    }
    // (as it was before stills were told apart: every frame with no new picture slow; for MARE_SPEED_LOG's comparison)
    int RawPercent() const { return (kFrames - m_rawCount) * 100 / kFrames; }
    void Clear() {
        const int gap = m_gap;
        const bool seen = m_seen;
        *this = GameSpeed();
        m_gap = gap;
        m_seen = seen;
    }

  private:
    void Put(uint8_t slow) {
        m_count += slow - m_slow[m_at];
        m_slow[m_at] = slow;
        m_at = (m_at + 1) % kFrames;
    }
    uint8_t m_slow[kFrames] = {}, m_raw[kFrames] = {};
    int m_count = 0, m_rawCount = 0;
    size_t m_at = 0;
    int m_run = 0, m_gap = 0;
    bool m_seen = false;
};

} // namespace port
