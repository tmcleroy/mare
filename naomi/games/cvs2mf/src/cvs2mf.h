// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Capcom vs. SNK 2's Japanese disc (set cvs2mf, GDL-0007A): the US disc's facts (games/cvs2/src/cvs2.h) where they are
// the same, and its own addresses where they are not. The records' layouts are the same on both discs (the
// decompilation's structures differ only past what is used here); the program and its data sit elsewhere. Each address
// was found from the US one by its name in the decompilation's two symbol maps (gibletto/cvs2-naomi-dc's symbols.txt
// and symbols_us.txt: the same name, the same offset from it; tools/sym.py), then checked in this disc's RAM
// (games/cvs2mf/PROGRESS.md)
#pragma once

#include "../../cvs2/src/cvs2.h"

namespace naomicomp::cvs2mf {

using namespace cvs2; // (what is the same; the names below are this disc's own)

constexpr uint32_t kCredits = 0x0C292E6C;    // (US 0x0C2945AC)
constexpr uint32_t kHealthP1 = 0x0C240C68;   // (the first fighter's work, pl_work, + 0x148; US 0x0C2419A8)
constexpr uint32_t kScene = 0x0C206998;      // (US 0x0C2076D8)
constexpr uint32_t kMatchPointer = 0x0C224B70; // (Sys; US 0x0C2258B4)
constexpr uint32_t kSys = 0x0C224B74;        // (sys_work; US 0x0C2258B8)
constexpr uint32_t kFightStepRoutine = 0x0C056700; // (game_move_sub, the same code; US 0x0C056A24)
constexpr uint32_t kThings = 0x0C240B08;     // (shot_top; US 0x0C241848)
constexpr uint32_t kComputerLevelTimes8 = 0x0C25C96C; // (US 0x0C25E0AC)
constexpr uint32_t kPlayersIn = kSys + 0x2C; // (US 0x0C2258E4)
constexpr uint32_t kSelectScreen = 0x0C254BF0, kSelectStep = 0x0C254BF4; // (sel_w; US 0x0C255930)
// Who has won the match (online sets: cvs2.h kMatchWon, kVersus, kRoundWon) is at the same offsets in this disc's system
// work (the two versions' system work differs only from +0x179 on). Checked headless: a two-player ratio match of four
// rounds (round winners 2, 1, 2, 2) kept +0x106 at 0 through the first three and set it to 2 as the fourth's end was
// taken in, +0x110 at 1 throughout; the match against the computer after it, +0x110 at 0. A one-player game, player 1
// idle: the computer won the match, +0x106 2, +0x110 at 0
// Past the system work's 0x200 bytes (the US disc's is 0x204: its second version added fields) the stage and the
// camera are variables of their own, so 4 bytes nearer the work here (stage_no and the camera, checked in a fight on
// Kinderdijk: stage 3, the camera 0, -192, 192)
constexpr uint32_t kStage = 0x5D4, kCameraMiddle = 0x52A, kCameraLeft = 0x572, kCameraRight = 0x574;
constexpr uint32_t kStageAt = kSys + kStage;
constexpr uint32_t kTeams = 0x0C241040;      // (pl_work + 0x520; US 0x0C241D80)
constexpr uint32_t kCamera = 0x0C224F88;     // (cam_w; US 0x0C225CD0)
// The first version's guard settings end one sooner: it has no 12 of the US disc's, so never guarding is 12
// (the decompilation's NO_GUARD, pl_sub.c)
constexpr uint8_t kGuardNever = 12;

constexpr uint32_t kHitTaken = 0x0C0611F4;   // (no_guard_set; US 0x0C06181C)

} // namespace naomicomp::cvs2mf
