// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// Time a thread stood still for the display: for a picture before to be shown, or for a place in the window's queue. It isn't
// work: a compositor that lets so many pictures through a second (gamescope's frame limit) holds the port for as long as it likes.
#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace port::waits {

inline thread_local uint64_t shownNs = 0; // (this thread's, since it began)

// (from its making to its end)
struct Shown {
    std::chrono::steady_clock::time_point from = std::chrono::steady_clock::now();
    Shown() = default;
    Shown(const Shown &) = delete;
    Shown &operator=(const Shown &) = delete;
    ~Shown() { shownNs += static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - from).count()); }
};

// The shader's thread (shading.h), since it began: its pictures drawn, all their time, and that in which the window took them
inline std::atomic<uint64_t> shaded{0}, shadedNs{0}, swapNs{0};

// (debugging aid, MARE_SHOWN_TIMES=FILE: a line for each picture the window took: its number, those it never took left out, when
// the frame it is of was begun, when the window had it, and the press it is the first to show (0: none), in milliseconds; and
// "L" and what the input lag readout's port part took for a press)
inline uint64_t frameBegunNs = 0, pressedNs = 0; // (the game's thread's)
inline FILE *ShownTimes() {
    static FILE *const log = getenv("MARE_SHOWN_TIMES") ? fopen(getenv("MARE_SHOWN_TIMES"), "w") : nullptr;
    return log;
}
inline void Readout(double ms) {
    if (FILE *const log = ShownTimes()) {
        fprintf(log, "L %.2f\n", ms);
    }
}
struct Picture {
    uint64_t number = 0, begunNs = 0, pressNs = 0;
    static Picture Next() {
        static uint64_t last = 0; // (that thread's)
        return {++last, frameBegunNs, pressedNs};
    }
    void Taken(uint64_t nowNs) const {
        if (FILE *const log = ShownTimes()) {
            fprintf(log, "%llu %.3f %.3f %.3f\n", static_cast<unsigned long long>(number), begunNs / 1e6, nowNs / 1e6, pressNs / 1e6);
        }
    }
};

} // namespace port::waits
