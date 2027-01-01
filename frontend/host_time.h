// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE, from spelunkomp.
//
// The host's own time a frame: how long this machine takes to make a frame (the board's frame, run-ahead's and
// rollback's frames, the picture's drawing and handing to the GPU), from the top of the frame's loop to the present, so
// without the waits for the screen or the board's pace. The speed readout's main number is the game's own (its
// slowdown, which is the board's); this tells it from the machine's. A board's frame is 16.7 ms (the CV1000's; 17.4 on
// Cave's 68000 board, 16.9 on the PGM): a machine whose time is near or over that cannot keep up. Waits for the GPU
// outside the present (a GPU slower than the game) are in it too. In game.log by the options in use (frontend/perf_log.h),
// and on the readout as the last second's mean when the Speed readout is "On, with the host's time". Only frames
// run and shown are counted: not those run unseen (straight to the title, on the way to a stage), stopped or under the
// menu. The line is made here and written by the log's thread (frontend/log_later.h): the game's frame does not wait on
// game.log's disk.
#pragma once

#include "log_later.h"
#include "perf_log.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>

namespace port {

class HostTime {
public:
    explicit HostTime(double frameMs)
        : log(frameMs, [](const std::string &line) { LogLater(stdout, line); }) {}
    // A frame's time, `ns` of work; `waitedNs` beside it in which the port stood still for the display (waits.h), which is no work.
    // `atPace`: at the board's, so the log's too
    void Add(uint64_t ns, uint64_t waitedNs, bool atPace) {
        const float ms = static_cast<float>(ns / 1e6);
        m_recentSum += ms - m_recent[m_recentAt];
        m_recent[m_recentAt] = ms;
        m_recentAt = (m_recentAt + 1) % kRecent;
        m_recentCount = std::min(m_recentCount + 1, kRecent);
        if (atPace) {
            log.Frame(ns, waitedNs);
        } else {
            log.Away();
        }
    }
    // The last second's mean (the last 60 frames counted), in ms; 0 before any
    double RecentMs() const {
        return m_recentCount ? m_recentSum / m_recentCount : 0;
    }
    // At the end: the last line, written before this returns, ahead of what the end writes after it
    void Report() {
        log.Report(true);
        LogFlush();
    }

    PerfLog log;

private:
    static constexpr int kRecent = 60;
    float m_recent[kRecent] = {};
    double m_recentSum = 0;
    int m_recentAt = 0, m_recentCount = 0;
};

} // namespace port
