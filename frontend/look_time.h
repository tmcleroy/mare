// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// When a frame of the input lag search may be run: only in time left over after a picture, never where the next frame would be late for
// it. A readout must not slow the game: where there is no such time the search waits, and the readout says "?" meanwhile.
// (Until 2026-12-29 one was run a second all the same, in a frame's own time: a late frame a second in Tekken 3 and Soulcalibur with
// One frame less on a Steam Machine.)
#pragma once

#include <algorithm>

namespace port {

class LookTime {
public:
    // The time to have left to run one, in ns; until one has been timed, `unknown` or what is thought (Worked), the longer
    double Need(double unknown) const { return m_ns > 0 ? m_ns * 1.25 : std::max(unknown, m_guess * 1.1); }
    // One was run, in `ns`: a slow one counts at once
    void Ran(double ns) {
        if (m_ns > 0) { // (the first is no measure of the least: its memory is new)
            m_least = m_least > 0 ? std::min(m_least, ns) : ns;
        }
        m_ns = m_ns > 0 ? std::max(ns, m_ns * 0.9 + ns * 0.1) : ns;
    }
    // One has waited for a second: a slow one is forgotten bit by bit, never to less than any has taken (or is thought to)
    void Waited() { m_ns = m_ns > 0 ? std::max(m_least > 0 ? m_least : m_guess, m_ns * 0.9) : 0; }
    // A frame shown took `ns` of work, of which a look's would be about `look`
    void Worked(double ns, double look) {
        m_work = std::max(ns, m_work * 0.99);
        m_guess = m_guess > 0 ? m_guess * 0.95 + look * 0.05 : look; // (the usual: one long frame says nothing of a look)
    }
    // Paced by the screen, just after a picture is shown, the next frame to be shown a frame (`frameNs`) on: the time left before it has
    // to start, 0 or less if none
    double LeftBeforeRefresh(double frameNs) const { return m_work > 0 ? frameNs * 0.9 - m_work * 1.1 : 0; }

private:
    double m_ns = 0, m_least = 0, m_work = 0, m_guess = 0;
};

} // namespace port
