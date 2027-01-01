// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Marvel vs. Capcom 2: a round's steps, written again as C++ (rewrites: runtime/rewrite.h, docs/READABLE.md). Once a
// frame the game runs the round record's step (0x0C2F8338: 0 set up, 1 and 2 the characters coming in, 3 READY, 4 the
// fight, 5 on the round's end) and then the routine after it; in the fight the round ends when a side's three
// characters are all out of health, or when the clock runs out (the side with more health left wins).
//
// The registers each leaves are the game's code's, kept as it leaves them (the rewrites are checked against it at
// every call with NAOMICOMP_REWRITE_CHECK=1).
#include "../../../machine/sh4.h"
#include "../../../runtime/rewrite.h"
#include "mvsc2.h"

namespace naomicomp {

namespace {
    using rewrite::Guest;
    using rewrite::Sext16;
    using rewrite::Sext8;
    using namespace mvsc2;

    // The routines (addresses of their blocks are named where the game's code is followed)
    // (the decompilation's names, vs_sys.c, in brackets)
    constexpr uint32_t kRoundStepRoutine = 0x0C03856C; // (vs_sys_move)
    constexpr uint32_t kStepTable = 0x0C23B6BC;  // the steps' routines (words)
    constexpr uint32_t kAfterStep = 0x0C039292;  // the routine the step's goes on to (naomi_level_disp)
    constexpr uint32_t kRoundFighting = 0x0C03876E; // (vs_move_fight)
    constexpr uint32_t kKnockedOut = 0x0C0387D8;    // (ko_ck)
    constexpr uint32_t kClockRunning = 0x0C0390BA; // (the game's code, round_time_ck: 0 once the clock has run out)
    constexpr uint32_t kTimeUp = 0x0C038814;       // (time_over_ck)
    constexpr uint32_t kRoundOver = 0x0C038908;   // (the game's code, round_end_set: the round's end, step 5)
    constexpr uint32_t kSideWins = 0x0C0388A0, kOtherSideWins = 0x0C0388AA, kDraw = 0x0C0388B4; // (win_set_1p, win_set_2p, draw_set)

    // A side's total health: its three characters' (team slots side, side + 2, side + 4), each read as a signed word
    // in the order the game's code reads them, the registers left as it leaves them
    uint32_t Health(SH4 &c, uint32_t slot) {
        return Sext16(c.Read16(kCharacters + slot * kCharacterSize + kHealth));
    }

    // 0x0C0388A0 / 0x0C0388AA / 0x0C0388B4: the round's result set (0 player 1's side won, 1 player 2's, 0xFF a
    // draw), r0 1 (a result)
    void SetResult(Guest &g, uint8_t result) {
        SH4 &c = g.c;
        g.Block(result == 0 ? kSideWins : result == 1 ? kOtherSideWins : kDraw);
        c.R[0] = kRoundResult;
        if (result == 0) {
            c.R[1] = 0;
        } else {
            c.R[3] = result == 1 ? 1 : 0xFFFFFFFFu;
        }
        c.Write8(c.R[4] + kRoundResult, result);
        c.R[0] = 1;
        g.Return();
    }

    // 0x0C0387D8. Is a side knocked out (all three of its characters out of health)? r0 1 and the result set if so
    // (both: a draw), r0 0 if not. r4 the round record
    void KnockedOut(Guest &g) {
        SH4 &c = g.c;
        g.Block(kKnockedOut);
        c.R[5] = kCharacters;
        c.R[3] = Health(c, 2);
        c.R[6] = Health(c, 0) + c.R[3];
        c.R[2] = Health(c, 4);
        c.R[6] += c.R[2];
        c.R[3] = Health(c, 3);
        c.R[1] = Health(c, 1) + c.R[3];
        c.R[0] = kCharacterSize * 5 + kHealth;
        c.R[5] = Health(c, 5) + c.R[1];
        const uint32_t one = Sext16(c.R[6]), two = Sext16(c.R[5]);
        c.R[3] = one;
        c.R[2] = two;
        c.R[3] += c.R[2];
        c.T = c.R[3] == 0;
        if (c.T) {
            return SetResult(g, 0xFF); // (both out at once)
        }
        g.Block(0x0C038804);
        c.R[5] = two;
        c.T = two == 0;
        if (c.T) {
            return SetResult(g, 0);
        }
        g.Block(0x0C03880A);
        c.R[6] = one;
        c.T = one == 0;
        if (c.T) {
            return SetResult(g, 1);
        }
        g.Block(0x0C038810);
        c.R[0] = 0;
        g.Return();
    }

    // 0x0C038814. The clock has run out: the side with more health left wins (the same: a draw). One rule more: a
    // round won so by the computer's character 25 goes to the other side when the game's byte at +0x8B of the record
    // 0x0C2D6F84 points at is set. r4 the round record
    void TimeUp(Guest &g) {
        SH4 &c = g.c;
        g.Block(kTimeUp);
        g.Push(c.R[14]);
        c.R[0] = 1;
        c.R[14] = c.R[4];
        c.R[4] = kCharacters;
        g.Push(c.PR);
        const uint32_t round = c.R[14];
        c.Write8(round + kRoundTimeUp, 1);
        c.R[3] = Health(c, 2);
        c.R[7] = Health(c, 0) + c.R[3];
        c.R[2] = Health(c, 4);
        c.R[7] += c.R[2];
        c.R[3] = Health(c, 3);
        c.R[5] = Sext16(c.R[7]);
        c.R[6] = Health(c, 1) + c.R[3];
        c.R[0] = kCharacterSize * 5 + kHealth;
        c.R[2] = Health(c, 5);
        c.R[6] += c.R[2];
        c.R[4] = Sext16(c.R[6]);
        const int32_t one = static_cast<int32_t>(c.R[5]), two = static_cast<int32_t>(c.R[4]);
        c.T = one == two;
        if (c.T) {
            // (the same health: a draw, the routine's own return)
            g.Block(0x0C038848);
            c.PR = g.Pop();
            c.R[4] = round;
            c.R[14] = g.Pop();
            return SetResult(g, 0xFF);
        }
        g.Block(0x0C038850);
        c.T = one > two;
        c.R[4] = round;
        if (c.T) {
            g.Block(0x0C038854);
            c.PR = 0x0C038858;
            SetResult(g, 0);
            g.Block(0x0C038858);
        } else {
            g.Block(0x0C03885C);
            c.PR = 0x0C038860;
            SetResult(g, 1);
        }
        // The winner's first character
        g.Block(0x0C038860);
        c.R[0] = kRoundResult;
        const uint32_t winner = Sext8(c.Read8(round + kRoundResult));
        c.R[3] = winner;
        c.R[2] = round + kRoundTeams;
        c.R[0] = 0x8B;
        c.R[4] = winner * 12 + c.R[2];
        c.R[2] = kGameRecordPointer;
        c.R[3] = c.Read32(kGameRecordPointer);
        c.R[1] = Sext8(c.Read8(c.R[3] + 0x8B));
        c.T = c.R[1] == 0;
        c.R[4] = c.Read32(c.R[4]);
        const uint32_t character = c.R[4];
        auto done = [&]() {
            g.Block(0x0C03889A);
            c.PR = g.Pop();
            g.Return();
            c.R[14] = g.Pop();
        };
        if (!c.T) {
            return done();
        }
        g.Block(0x0C03887E); // (bf/s not taken: its delay slot starts the next block)
        c.R[0] = c.Read8(character + kCharacterId);
        c.T = c.R[0] == 25;
        if (!c.T) {
            return done();
        }
        g.Block(0x0C038888);
        c.R[0] = kIsComputer;
        c.R[1] = Sext8(c.Read8(character + kIsComputer));
        c.T = c.R[1] == 0;
        if (c.T) {
            return done();
        }
        g.Block(0x0C038890);
        c.R[0] = kRoundResult;
        c.R[3] = 1;
        c.R[2] = Sext8(c.Read8(round + kRoundResult)) ^ c.R[3];
        c.Write8(round + kRoundResult, static_cast<uint8_t>(c.R[2]));
        c.PR = g.Pop();
        g.Return();
        c.R[14] = g.Pop();
    }

    // 0x0C03876E. Step 4, a frame of the fight: the step's own countdown (+0x12; at 0 the record's +1 becomes 1), then
    // a knock-out or the clock run out end the round (on to the round's end, 0x0C038908). r4 the round record
    void RoundFighting(Guest &g) {
        SH4 &c = g.c;
        g.Block(kRoundFighting);
        g.Push(c.R[14]);
        c.R[14] = c.R[4];
        g.Push(c.PR);
        const uint32_t round = c.R[14];
        c.R[0] = Sext16(c.Read16(round + kRoundCountdown));
        c.T = c.R[0] == 0;
        if (c.T) {
            g.Block(0x0C03878A);
        } else {
            g.Block(0x0C03877A);
            c.R[0] = Sext16(c.Read16(round + kRoundCountdown) - 1u);
            c.Write16(round + kRoundCountdown, static_cast<uint16_t>(c.R[0]));
            c.T = static_cast<int32_t>(c.R[0]) > 0;
            if (c.T) {
                g.Block(0x0C03878A);
            } else {
                g.Block(0x0C038786);
                c.R[0] = 1;
                c.Write8(round + 1, 1);
            }
        }
        c.R[4] = round;
        g.Call(kKnockedOut, 0x0C03878E);
        c.T = c.R[0] == 0;
        if (c.T) {
            g.Block(0x0C038792);
            c.R[4] = round;
            g.Call(kClockRunning, 0x0C038796);
            c.T = c.R[0] == 0;
            if (!c.T) {
                // (still fighting)
                g.Block(0x0C0387A6);
                c.PR = g.Pop();
                g.Return();
                c.R[14] = g.Pop();
                return;
            }
            g.Block(0x0C03879A);
            c.R[4] = round;
            g.Call(kTimeUp, 0x0C03879E);
        } else {
            g.Block(0x0C03879E);
        }
        // The round is over
        c.PR = g.Pop();
        c.R[4] = round;
        c.R[14] = g.Pop();
        g.GoTo(kRoundOver);
    }

    bool InTheFight(SH4 &c) {
        return c.Read8(kRound) == kRoundFought;
    }

    // 0x0C03856C. Once a frame: the round's step (its routine from the table, r4 the round record), then 0x0C039292
    void RoundStep(Guest &g) {
        SH4 &c = g.c;
        g.Block(kRoundStepRoutine);
        c.R[2] = kRound;
        c.R[0] = kStepTable;
        g.Push(c.PR);
        c.R[3] = static_cast<uint32_t>(c.Read8(kRound)) * 4;
        c.R[3] = c.Read32(kStepTable + c.R[3]);
        c.R[4] = kRound;
        g.Call(c.R[3], 0x0C03857E);
        c.PR = g.Pop();
        g.GoTo(kAfterStep);
    }
} // namespace

std::vector<rewrite::Rewrite> RoundRewrites() {
    return {
        // (the bytes checked: each routine's code with the literals it reads; tools/routine_crc.py)
        // (RoundStep only in the fight: the other steps' routines write to the sound chip, which a rewrite that steps
        // aside could not undo)
        {kRoundStepRoutine, "RoundStep", RoundStep, 0, 0x40, 0x381BCF61u, InTheFight},
        {kRoundFighting, "RoundFighting", RoundFighting, 0, 0x3E, 0xA9626690u},
        {kKnockedOut, "KnockedOut", KnockedOut, 0, 0x130, 0x1697A792u},
        {kTimeUp, "TimeUp", TimeUp, 0, 0xF4, 0x91D5F391u},
    };
}

} // namespace naomicomp
