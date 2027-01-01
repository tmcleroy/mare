// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Capcom vs. SNK 2: the test of whether a character guards, written again as C++ (a rewrite: runtime/rewrite.h,
// docs/READABLE.md). A character's free states ask it (0x0C06DAEC, from 0x0C06A2E0's and 0x0C06BEAC's routines, pl_mv120
// and sleep_param_set's) and go into guarding (state 6, 0x0C06DBC8, pl_guard_set) when it says so: the character can
// guard now (not in a guard break, an Original Combo, the air, or played by the computer, which guards by its own
// routines; its side's training setting is not "never"), holds back, and something of the other side's is near enough to
// guard against: a thing thrown with its attack box out, or the other character in an attack whose move's frame has an
// entry in the computer's dodge tables. The decompilation's names (pl_guard_ck2, pl_guard_ck) in brackets.
#include "../../../machine/sh4.h"
#include "../../../runtime/rewrite.h"
#include "cvs2.h"

namespace naomicomp {

namespace {
    using rewrite::Guest;
    using rewrite::Sext16;
    using rewrite::Sext8;
    using namespace cvs2;

    constexpr uint32_t kWantsToGuard = 0x0C06DAEC; // (pl_guard_ck2; its copy 0x0C06DA10 pl_guard_ck)
    // The things thrown and the like (cvs2.h kThings: a list, the first's pointer here, each the next's at +12)
    constexpr uint32_t kObjects = kThings;
    constexpr uint32_t kNext = kThingNext, kObjectActive = kThingActive, kObjectKind = kThingKind, kObjectSpent = kThingSpent;
    constexpr uint8_t kThrown = kThingThrown;
    // Frames each side has held back (a byte each, counted to 40 while it holds back and could guard; gp_guard_timer)
    constexpr uint32_t kHeldBackFrames = 0x0C25E042;
    constexpr uint8_t kHeldBackMost = 40;
    // The player's record (its start: kHealthP1 - kRecordFromHealth; PLAYER_WORK):
    constexpr uint32_t kGuardBreak = 0x1A6;    // byte: the frames of a guard break, counted down (grd_disable)
    constexpr uint32_t kOriginalCombo = 0x15E; // 16 bits: the A groove's Original Combo's frames left (oricom_flag)
    constexpr uint32_t kSideOf = 0x54C;        // byte: 0 player 1's side, 1 player 2's (pl_id)
    constexpr uint32_t kByComputer = kComputerPlays; // byte: the computer plays the side (pl_enemy_flag)
    constexpr uint32_t kHeld = 0x504;          // 16 bits: the controls held, as the character reads them, by the
                                               // other side's place (pl_sp_buff; bit 3 back)
    constexpr uint16_t kHeldBack = 0x0008;
    constexpr uint32_t kInAir = 0x15B;         // byte: set in the air (jump_flag)
    constexpr uint32_t kAnimationFrame = kFrame; // the current animation frame (code_ptr; byte 9 atck_no: its attack box, 0 none)
    // (kOpponent, kSideByte, kAttacking and kMoveFrame: cvs2.h)
    // The system work's training guard setting, a byte a side (cvs2.h kSysGuard, guard_type; never: kGuardNever)
    constexpr uint32_t kMatchSideState = kSysGuard;
    constexpr uint8_t kMatchNoGuard = kGuardNever;

    // The game has the routine twice, byte for byte (0x0C06DA10 and 0x0C06DAEC, called from different states): the
    // C++ is written at the second's addresses, and `At` moves them to the copy being run
    struct Copy {
        uint32_t base;
        uint32_t At(uint32_t address) const {
            return address - kWantsToGuard + base;
        }
    };

    // The answer, r0, as the routine's two returns leave it
    void Answer(Guest &g, const Copy &copy, bool yes) {
        SH4 &c = g.c;
        if (yes) {
            g.Block(copy.At(0x0C06DB8E));
            c.R[0] = 1;
        } else {
            c.R[0] = 0;
        }
        g.Return();
    }

    // 0x0C06DAEC (and 0x0C06DA10). r4 the character's record: r0 1 if it guards now, 0 if not
    void WantsToGuard(Guest &g, const Copy &copy) {
        SH4 &c = g.c;
        const uint32_t me = c.R[4];
        auto no = [&](uint32_t block) {
            g.Block(copy.At(block)); // (0x0C06DB9A, or 0x0C06DB92 after which it runs on)
            Answer(g, copy, false);
        };
        g.Block(copy.At(kWantsToGuard));
        c.R[6] = c.Read32(me + kOpponent);
        c.R[0] = kGuardBreak;
        c.R[3] = Sext8(c.Read8(me + kGuardBreak));
        c.T = c.R[3] == 0;
        if (!c.T) {
            return no(0x0C06DB9A);
        }
        g.Block(copy.At(0x0C06DAF8));
        c.R[0] = kOriginalCombo;
        c.R[3] = Sext16(c.Read16(me + kOriginalCombo));
        c.T = c.R[3] == 0;
        if (!c.T) {
            return no(0x0C06DB9A);
        }
        g.Block(copy.At(0x0C06DB00));
        c.R[2] = kSideOf + me;
        c.R[3] = kMatchPointer;
        c.R[1] = kMatchSideState;
        c.R[2] = Sext8(c.Read8(c.R[2]));
        c.R[0] = c.Read32(kMatchPointer) + kMatchSideState;
        c.R[0] = Sext8(c.Read8(c.R[0] + c.R[2]));
        c.T = c.R[0] == kMatchNoGuard;
        if (c.T) {
            return no(0x0C06DB9A);
        }
        g.Block(copy.At(0x0C06DB14));
        c.R[0] = kByComputer;
        c.R[3] = Sext8(c.Read8(me + kByComputer));
        c.T = c.R[3] == 0;
        if (!c.T) {
            return no(0x0C06DB9A);
        }
        // Holding back (else the count of frames held back starts again)
        g.Block(copy.At(0x0C06DB1C));
        c.R[5] = kHeldBackFrames;
        c.R[0] = c.Read16(me + kHeld);
        c.T = (c.R[0] & kHeldBack) == 0;
        if (c.T) {
            g.Block(copy.At(0x0C06DB92));
            c.R[3] = 0;
            c.R[0] = Sext8(c.Read8(me + kSideOf));
            c.Write8(c.R[5] + c.R[0], 0);
            c.R[0] = 0;
            return g.Return();
        }
        g.Block(copy.At(0x0C06DB28));
        c.R[2] = kHeldBackMost;
        c.R[0] = Sext8(c.Read8(me + kSideOf));
        c.R[3] = Sext8(c.Read8(c.R[5] + c.R[0]));
        c.T = static_cast<int32_t>(c.R[3]) >= static_cast<int32_t>(c.R[2]);
        if (c.T) {
            g.Block(copy.At(0x0C06DB3E));
        } else {
            g.Block(copy.At(0x0C06DB34));
            c.R[0] = Sext8(c.Read8(me + kSideOf));
            c.R[3] = Sext8(c.Read8(c.R[5] + c.R[0])) + 1;
            c.Write8(c.R[5] + c.R[0], static_cast<uint8_t>(c.R[3]));
        }
        c.R[0] = kInAir;
        c.R[2] = Sext8(c.Read8(me + kInAir));
        c.T = c.R[2] == 0;
        if (!c.T) {
            return no(0x0C06DB9A);
        }
        // Something thrown of the other side's, its attack box out
        g.Block(copy.At(0x0C06DB46));
        c.R[5] = c.Read32(kObjects);
        c.T = c.R[5] == 0;
        if (!c.T) {
            g.Block(copy.At(0x0C06DB4E));
            for (;;) {
                const uint32_t thing = c.R[5];
                // (this thing: active, thrown, not spent, the other side's, its attack box out)
                const bool found = [&] {
                    c.R[0] = Sext8(c.Read8(thing + kObjectActive));
                    c.T = c.R[0] == 0;
                    if (c.T) {
                        return false;
                    }
                    g.Block(copy.At(0x0C06DB54));
                    c.R[0] = Sext8(c.Read8(thing + kObjectKind));
                    c.T = c.R[0] == kThrown;
                    if (!c.T) {
                        return false;
                    }
                    g.Block(copy.At(0x0C06DB5A));
                    c.R[0] = kObjectSpent;
                    c.R[2] = Sext8(c.Read8(thing + kObjectSpent));
                    c.T = c.R[2] == 0;
                    if (!c.T) {
                        return false;
                    }
                    g.Block(copy.At(0x0C06DB62));
                    c.R[0] = kSideByte;
                    c.R[3] = Sext8(c.Read8(me + kSideByte));
                    c.R[1] = Sext8(c.Read8(thing + kSideByte));
                    c.T = c.R[3] == c.R[1];
                    if (c.T) {
                        return false;
                    }
                    g.Block(copy.At(0x0C06DB6C));
                    c.R[0] = kAnimationFrame;
                    c.R[2] = c.Read32(thing + kAnimationFrame);
                    c.R[0] = Sext8(c.Read8(c.R[2] + 9));
                    c.T = c.R[0] == 0;
                    return !c.T;
                }();
                if (found) {
                    return Answer(g, copy, true);
                }
                g.Block(copy.At(0x0C06DB76));
                c.R[5] = c.Read32(thing + kNext);
                c.T = c.R[5] == 0;
                if (c.T) {
                    break;
                }
                g.Block(copy.At(0x0C06DB4E));
            }
        }
        // The other character in an attack that can be guarded from afar
        g.Block(copy.At(0x0C06DB7C));
        c.R[0] = kAttacking;
        c.R[2] = Sext8(c.Read8(c.R[6] + kAttacking));
        c.T = c.R[2] == 0;
        if (c.T) {
            return no(0x0C06DB9A);
        }
        g.Block(copy.At(0x0C06DB84));
        c.R[0] = kMoveFrame;
        c.R[1] = c.Read32(c.R[6] + kMoveFrame);
        c.R[0] = Sext8(c.Read8(c.R[1] + 3));
        c.T = static_cast<int32_t>(c.R[0]) >= 0;
        if (!c.T) {
            return no(0x0C06DB9A);
        }
        Answer(g, copy, true);
    }
    void WantsToGuardFirst(Guest &g) {
        WantsToGuard(g, {0x0C06DA10});
    }
    void WantsToGuardSecond(Guest &g) {
        WantsToGuard(g, {kWantsToGuard});
    }
} // namespace

std::vector<rewrite::Rewrite> GuardRewrites() {
    return {
        // (the bytes checked: the routine's code and literals; tools/routine_crc.py)
        {0x0C06DA10, "WantsToGuard", WantsToGuardFirst, 0, 0xDC, 0xD3346830u},
        {kWantsToGuard, "WantsToGuard2", WantsToGuardSecond, 0, 0xDC, 0xD3346830u},
    };
}

} // namespace naomicomp
