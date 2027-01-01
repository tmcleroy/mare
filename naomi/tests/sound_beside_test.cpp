// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
//
// The sound chip's thread (machine/sound_beside.h) and a board that is put back to an earlier moment, as Rewind, run-ahead, Draw at once
// and online play do it, tens of thousands of times: the chip must never run past what the board has asked for, and is never at any
// other sample after it than the board put it to.
#include "../machine/sound_beside.h"

#include <cstdio>

namespace {
struct Counter { // (a chip that only counts, and says when it was run further than asked)
    std::atomic<uint64_t> samples{0}, allowed{0}, past{0};
    void Run(uint64_t to) {
        while (samples.load(std::memory_order_relaxed) < to) {
            if (samples.fetch_add(1) + 1 > allowed.load()) {
                past++;
            }
        }
    }
};
} // namespace

int main() {
    constexpr int kTurns = 60000;
    Counter chip;
    uint64_t moved = 0, base = 1000;
    {
        naomicomp::SoundBesideOf<Counter> beside(chip);
        for (int turn = 0; turn < kTurns; turn++) {
            // (a stretch run ahead, a few samples at a time as the board's lines come)
            for (uint64_t to = base; to < base + 40; to += 1 + static_cast<uint64_t>(turn % 5)) {
                chip.allowed = to;
                beside.Post(to);
            }
            beside.Sync();
            // (put back: the board waited for the chip, sets it, and tells the thread)
            chip.allowed = base;
            chip.samples = base;
            beside.Restart();
            for (int wait = 0; wait < 200; wait++) {
                beside.Pause();
            }
            moved += chip.samples != base;
            beside.Sync();
            chip.samples = base; // (one fault counted once)
            // (and on by the game's thread itself, as where the chip's interrupt is on)
            chip.allowed = base + 1;
            chip.Run(base + 1);
            beside.Restart();
            base++;
        }
    }
    if (moved || chip.past) {
        printf("FAILED: sound beside: put back %d times, the chip had run on by itself after %llu of them (%llu samples past the board)\n", kTurns,
               static_cast<unsigned long long>(moved), static_cast<unsigned long long>(chip.past.load()));
        return 1;
    }
    printf("ok: sound beside: put back %d times, the chip never past the board\n", kTurns);
    return 0;
}
