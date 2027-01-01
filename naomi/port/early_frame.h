// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp; from cps2recomp's port/early_frame.h.
//
// Early frame (the Game page's): a press starts the next frame at once, before the board's own read of the controls. What
// is meant together lands a few milliseconds apart, though: three buttons, or a fireball's punch and its last forward. So
// until the board would have read the controls, that frame is put back and run again with what has come since, and shown
// in place of the one before (port/main.cpp, earlyRedo). A frame with a button's change in it then has what the board would
// have read, directions and all: the buttons and what they are pressed with are never apart where the board has them
// together. A direction after a direction, with no button, is not added: each has its own frame, so a motion is never
// shortened. cps2recomp's tools/check_early_frame.cpp tries these rules with the timing of real moves.
#pragma once

#include "rollback.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <random>
#include <vector>

namespace naomicomp {

// The buttons and the directions (port/bindings.h: Button 1 to 6, and Up, Down, Left, Right) a frame is run again for
inline constexpr uint16_t kEarlyButtons = 0x03f0, kEarlyDirections = 0x3c00;

// A player's controls for a frame run early with `read` (the frame before it with `before`), now that `held` is held:
// `read` itself where there is nothing to run it again for. A button the frame had that is let go again is a tap, which the
// next frame ends
inline constexpr uint16_t EarlyAmended(uint16_t before, uint16_t read, uint16_t held) {
    const uint16_t had = static_cast<uint16_t>((before ^ read) & kEarlyButtons);
    const uint16_t since = static_cast<uint16_t>((read ^ held) & (kEarlyButtons | kEarlyDirections));
    return (had || (since & kEarlyButtons)) && !(had & since) ? static_cast<uint16_t>(read ^ since) : read;
}

// ... every player's, 16 bits each
inline constexpr uint64_t EarlyAmendedAll(uint64_t before, uint64_t read, uint64_t held) {
    uint64_t all = 0;
    for (int at = 0; at < 64; at += 16) {
        all |= static_cast<uint64_t>(EarlyAmended(static_cast<uint16_t>(before >> at), static_cast<uint16_t>(read >> at),
                                                  static_cast<uint16_t>(held >> at)))
               << at;
    }
    return all;
}

// What a look at the controls, in the wait for the next frame, says to do
enum class EarlyStep { Wait, Again, Start };
// The last frame's controls (`read`, the frame's before it `before`) and those held now. `pending`: the last frame can be run
// again, until the first look that is `due` (the board would have read its controls by now, and the next frame may start), and
// for that one too: what it sees may have come before, since the look before it or while the frame was run and shown. Then
// the frame is settled, run again or not. `may`: a frame can be run again now, without which none is started early
inline constexpr EarlyStep EarlyLook(uint64_t before, uint64_t read, uint64_t held, bool pending, bool due, bool may) {
    if (pending && EarlyAmendedAll(before, read, held) != read) {
        return EarlyStep::Again;
    }
    return due && may && held != read ? EarlyStep::Start : EarlyStep::Wait;
}

// The window's Early frame (port/main.cpp): the frame a press started, kept so that it can be run again with what comes
// before the board would have read the controls
struct EarlyFrame {
    bool started = false; // (the frame about to run was started by a press, in the wait for it)
    bool pending = false; // (the last frame run can be run again: until it is settled, or the next frame)
    bool again = false;   // (the wait found something to run it again for: the next turn of the loop does)
    bool settles = false; // (... for the last time: the board has read the controls by now)
    uint16_t before[2] = {}, read[2] = {}, whole[2] = {}; // (the controls of the frame before it, and its own; --early-test's)
    uint64_t heldBefore = 0, heldRead = 0; // (the same as the keys and the gamepads hold them, for the wait's looks)
    naomicomp::rollback::State state; // (the game before it, a page at a time; online, Netplay's own)
    const void *board = nullptr; // (and on which board, at which of its frames: anything else since, and it is not run again)
    uint64_t frame = 0;
    uint64_t starts = 0, rerun = 0; // (frames a press started, and run again: the log, as the game ends)
};

// NAOMICOMP_LAG_PROBE=BITS[:SEED] (checks): presses of player 1's BITS (hex) at made-up times on the host's clock, as fingers
// make them, whatever the board's frame (the lowest bit 4 ms before the others): held 50 to 150 ms, let go 150 to 450 ms. Logged at the end: from each press to the
// start of the frame that read it, and to that frame's picture handed to the screen (the refresh it goes up at, where the
// refreshes are followed). The port's own part of the input lag, measured by itself, without the screen-capture rig
struct LagProbe {
    uint16_t bits = 0;
    std::mt19937 rng;
    uint64_t nextAt = 0, downAt = 0;
    bool down = false, toStart = false, toShown = false;
    std::vector<double> startMs, shownMs;
    explicit LagProbe(const char *spec) {
        unsigned b = 0, seed = 1;
        if (spec && sscanf(spec, "%x:%u", &b, &seed) >= 1) {
            bits = static_cast<uint16_t>(b);
        }
        rng.seed(seed);
    }
    // What it holds now (ns, the host's clock)
    uint16_t Held(uint64_t now) {
        if (!bits) {
            return 0;
        }
        if (!nextAt) {
            nextAt = now + 500'000'000ull;
        }
        while (now >= nextAt) {
            down = !down;
            if (down) {
                downAt = nextAt;
                toStart = toShown = true;
            }
            nextAt += static_cast<uint64_t>(std::uniform_int_distribution<int>(down ? 50 : 150, down ? 150 : 450)(rng)) * 1'000'000ull;
        }
        // (the lowest of the bits first, the rest 4 ms later: two buttons as fingers press them)
        return !down ? 0 : now >= downAt + 4'000'000ull ? bits : static_cast<uint16_t>(bits & (~bits + 1));
    }
    // A frame starts with player 1's `held` (ns); its picture is handed to the screen at `shown`
    void Started(uint16_t held, uint64_t at) {
        if (toStart && (held & bits) && at >= downAt) {
            startMs.push_back(static_cast<double>(at - downAt) / 1e6);
            toStart = false;
        }
    }
    void Shown(uint16_t held, uint64_t at) {
        if (toShown && !toStart && (held & bits) && at >= downAt) {
            shownMs.push_back(static_cast<double>(at - downAt) / 1e6);
            toShown = false;
        }
    }
    static void Say(const char *what, std::vector<double> v) {
        if (v.empty()) {
            return;
        }
        std::sort(v.begin(), v.end());
        double sum = 0;
        for (double x : v) {
            sum += x;
        }
        fprintf(stderr, "lag probe: press to %s: %zu presses, mean %.2f ms, median %.2f, 5%% %.2f, 95%% %.2f, most %.2f\n", what,
                v.size(), sum / static_cast<double>(v.size()), v[v.size() / 2], v[v.size() / 20], v[v.size() * 19 / 20], v.back());
    }
    void Report() const {
        Say("the frame's start", startMs);
        Say("its picture handed to the screen", shownMs);
    }
};

static_assert(EarlyAmended(0, 0x0200, 0x0300) == 0x0300, "a second button just after the first is read with it");
static_assert(EarlyAmended(0, 0x0400, 0x0c00) == 0x0400, "a direction after a direction keeps its own frame");
static_assert(EarlyAmended(0, 0x0200, 0x0000) == 0x0200, "a tap keeps its frame");

} // namespace naomicomp
