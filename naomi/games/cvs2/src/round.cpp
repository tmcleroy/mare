// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Capcom vs. SNK 2: a round's fight, written again as C++ (rewrites: runtime/rewrite.h, docs/READABLE.md). In the
// match's fighting part (the match record's +3 = 2) the game runs, once a frame, the round's step (+4: 0-3 the round's
// introduction, 4 the fight, 5 on the round's end) by a jump from 0x0C0559C8 (the decompilation's game_body, s_play.c). In the fight the round clock runs (a
// second every N frames, by the board's setting) and the round is decided when the clock runs out or a side's health
// falls below 0; then the step moves on to 5 and the round's end is set up.
//
// The registers each leaves are the game's code's, kept as it leaves them (the rewrites are checked against it at every
// call with NAOMICOMP_REWRITE_CHECK=1).
#include "../../../machine/sh4.h"
#include "../../../runtime/rewrite.h"
#include "cvs2.h"

namespace naomicomp {

namespace {
    using rewrite::Guest;
    using rewrite::Sext16;
    using rewrite::Sext8;
    using namespace cvs2;

    constexpr uint32_t kRoundStepRoutine = 0x0C0559C8; // (game_body)
    constexpr uint32_t kStepTable = 0x0C1996FC;
    constexpr uint32_t kRoundClock = 0x0C056BA0;       // (game_round_end_ck)
    constexpr uint32_t kClockFramesReset = 0x0C0569C8; // (the game's code, round_timer_set: the frames of a second set again)
    // The players' records (player 1's; player 2's kSideStride on)
    constexpr uint32_t kPlayerOne = kHealthP1 - kRecordFromHealth, kPlayerTwo = kPlayerOne + kSideStride;

    uint32_t Match(SH4 &c) {
        return c.Read32(kMatchPointer);
    }

    // 0x0C056BA0 (game_round_end_ck). A frame of the round's clock, then the knock-out test. The clock does not run
    // with its kind at 3 (no clock), while the round's finish counts down (+0x11C), or while either character's +0x1A8
    // is set (a super's freeze); it counts the frames of a second (+0x10E) down, then the seconds (+0x10C), and at the
    // end decides the round on time. A side's health below 0 decides it and stops the fighting.
    void RoundClock(Guest &g) {
        SH4 &c = g.c;
        g.Block(kRoundClock);
        g.Push(c.R[14]);
        c.R[0] = 57;
        c.R[14] = kMatchPointer;
        g.Push(c.R[13]);
        g.Push(c.PR);
        c.R[4] = Match(c);
        c.R[0] = Sext8(c.Read8(c.R[4] + kTimeSetting));
        c.T = c.R[0] == kNoClock;
        c.R[13] = 1; // (the bt/s's delay slot, run either way)
        bool inBlock = false; // (the knock-out test's code reached by running on, not by a branch)
        [&] {
            if (c.T) {
                return;
            }
            g.Block(0x0C056BB2); // (not taken: the delay slot starts the next block)
            c.R[0] = kFinishTimer;
            c.R[2] = Sext16(c.Read16(c.R[4] + kFinishTimer));
            c.T = c.R[2] == 0;
            if (!c.T) {
                return;
            }
            g.Block(0x0C056BBC);
            c.R[0] = kFreezesClock;
            c.R[3] = kPlayerOne;
            c.R[1] = kPlayerTwo;
            c.R[2] = c.Read8(kPlayerOne + kFreezesClock);
            c.R[3] = c.Read8(kPlayerTwo + kFreezesClock);
            c.R[2] |= c.R[3];
            c.T = c.R[2] == 0;
            if (!c.T) {
                return;
            }
            // The frames of the second
            g.Block(0x0C056BD0);
            c.R[0] = kClockFrames;
            c.R[2] = Sext16(c.Read16(c.R[4] + kClockFrames) - 1u);
            c.Write16(c.R[4] + kClockFrames, static_cast<uint16_t>(c.R[2]));
            c.T = static_cast<int32_t>(c.R[2]) >= 0;
            if (c.T) {
                return;
            }
            g.Block(0x0C056BDE);
            g.Call(kClockFramesReset, 0x0C056BE2);
            // A second gone
            c.R[0] = kClockSeconds;
            c.R[3] = Match(c);
            c.R[2] = Sext16(c.Read16(c.R[3] + kClockSeconds) - 1u);
            c.Write16(c.R[3] + kClockSeconds, static_cast<uint16_t>(c.R[2]));
            c.T = static_cast<int32_t>(c.R[2]) >= 0;
            if (c.T) {
                return;
            }
            // Time up: the round decided, on time, the clock at 0
            g.Block(0x0C056BF2);
            c.R[4] = 0;
            c.R[2] = Match(c);
            c.Write8(c.R[2] + kRoundDecided, static_cast<uint8_t>(c.R[13]));
            c.R[3] = Match(c);
            c.Write8(c.R[3] + kRoundTimeUp, static_cast<uint8_t>(c.R[13]));
            c.R[3] = Match(c);
            c.Write16(c.R[3] + kClockSeconds, 0);
            c.R[0] = kClockFrames;
            c.R[3] = Match(c);
            c.Write16(c.R[3] + kClockFrames, 0);
            inBlock = true;
        }();
        // The knock-out test
        if (!inBlock) {
            g.Block(0x0C056C0C);
        }
        c.R[0] = kHealthOneAt;
        c.R[4] = kPlayerOne;
        c.R[3] = Sext16(c.Read16(kPlayerOne + kHealthOneAt));
        c.T = static_cast<int32_t>(c.R[3]) >= 0;
        bool knockedOut = !c.T;
        if (!knockedOut) {
            g.Block(0x0C056C16);
            c.R[0] = kHealthTwoAt;
            c.R[2] = Sext16(c.Read16(kPlayerOne + kHealthTwoAt));
            c.T = static_cast<int32_t>(c.R[2]) >= 0;
            knockedOut = !c.T;
        }
        if (knockedOut) {
            g.Block(0x0C056C1E);
            c.R[2] = Match(c);
            c.Write8(c.R[2] + kRoundDecided, static_cast<uint8_t>(c.R[13]));
            c.R[0] = kNoFighting;
            c.R[3] = Match(c);
            c.Write8(c.R[3] + kNoFighting, static_cast<uint8_t>(c.R[13]));
        } else {
            g.Block(0x0C056C2A);
        }
        c.PR = g.Pop();
        c.R[13] = g.Pop();
        g.Return();
        c.R[14] = g.Pop();
    }

    // 0x0C0559C8 (game_body). The round's step: its routine, from the table, by a jump
    void RoundStep(Guest &g) {
        SH4 &c = g.c;
        g.Block(kRoundStepRoutine);
        c.R[2] = kMatchPointer;
        c.R[1] = kStepTable;
        c.R[3] = Match(c);
        c.R[0] = Sext8(c.Read8(c.R[3] + kRoundStep)) << 2;
        c.R[3] = c.Read32(c.R[0] + c.R[1]);
        g.GoTo(c.R[3]);
    }
} // namespace

std::vector<rewrite::Rewrite> RoundRewrites() {
    return {
        // (the bytes checked: each routine's code with the literals it reads; tools/routine_crc.py)
        {kRoundStepRoutine, "RoundStep", RoundStep, 0, 0x54, 0x8F675C3Au},
        {kRoundClock, "RoundClock", RoundClock, 0, 0x12C, 0x20C7BBB8u},
    };
}

} // namespace naomicomp
