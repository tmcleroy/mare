// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Akatsuki Blitzkampf Ausf. Achse's RAM, as found (games/ausfache/PROGRESS.md says how)
#pragma once

#include <cstdint>

namespace naomicomp::ausfache {

// The credits (32 bits): the BIOS's coin library's credit state, which this game keeps at 0x8C0FBDD0 (docs/BIOS.md; +0x10
// the common credits)
constexpr uint32_t kCredits = 0x8C0FBDE0u;

// --- where the game is ---

// The scene: 1 the title, 17 how to play, 2 the character select, 8 the modes, 3 a match, 4 its winner
constexpr uint32_t kScene = 0x8C196C48u;
enum Scene : uint32_t { kSceneSelect = 2, kSceneMatch = 3, kSceneWinner = 4 };
// The round, in bits: bit 1 the players have their controls, bit 10 it is decided (0x20001 as it is announced, 0x20003 fought)
constexpr uint32_t kRound = 0x8C196C50u;
constexpr uint32_t kRoundFought = 0x00000002u, kRoundDecided = 0x00000400u;
// The clock: 60 less each frame, 3,600 to each second the board is set to (the screen counts from 99 whatever that is)
constexpr uint32_t kClock = 0x8C196C64u;
constexpr int32_t kClockSecond = 3600;
// The board's ROUND TIME as read on the title (0 to 4)
constexpr uint32_t kClockSetting = 0x8C196C68u;
constexpr int kRoundTimes[] = {60, 70, 80, 90, 99};
// Which of the computer's five ways of playing it has (0 the slowest to answer, 4 at once): one more each stage
constexpr uint32_t kComputerLevel = 0x8C196C84u;
constexpr uint32_t kComputerLevels = 5;
// The stage (0 to 12), chosen as the character select ends and read as the match is set up
constexpr uint32_t kStage = 0x8C196C94u;
constexpr const char *kStageNames[] = {"Grand stairs",       "Frozen forest", "City in the rain", "Plain",       "Buried ruin",
                                       "Container ship",     "Shrine, amber", "Cathedral",        "Steel works", "Hangar",
                                       "Mechanical cavern", "Shrine, snow",  "Grand stairs, gold"};

// The character select's time left, a variable of the script that runs it, which this points to: 60 less each frame, 3,600 to
// each second shown
constexpr uint32_t kSelectScript = 0x8C134A48u, kSelectTime = 0xF0;
constexpr int32_t kSelectTimeFull = 20 * 3600;

// --- the two sides, an entry each ---

constexpr uint32_t kSides = 0x8C196070u, kSideSize = 0x2EC;
constexpr uint32_t Side(int side) {
    return kSides + static_cast<uint32_t>(side) * kSideSize;
}
// In bits: bit 1 in the game, bit 3 has lost the match, bit 6 has chosen its character
constexpr uint32_t kIn = 0x02, kLost = 0x08, kChosen = 0x40;
// Its fighter (a pointer; 0 outside a match, and the computer's side always)
constexpr uint32_t kFighter = 0x29C;

// --- a fighter ---

constexpr uint32_t kCharacter = 0x0C;
// The position (floats: pixels of the 640 x 480 picture; the stage 1,600 across, 1,385 the ground and less above it)
constexpr uint32_t kPosX = 0x14, kPosY = 0x18;
constexpr float kGround = 1385;
// 1: the computer plays it; and the pad it is played with (a pointer, 0 for the computer's)
constexpr uint32_t kComputer = 0x30, kPad = 0xBEC;
// Each side's pad (0x154 bytes, player 2's after player 1's: what a two-player match's fighters point to)
constexpr uint32_t Pad(int side) {
    return 0x8C1959CCu + static_cast<uint32_t>(side) * 0x154u;
}
// The action's records (a pointer), the action's number and where it is in it
constexpr uint32_t kActions = 0x44, kAction = 0x48, kActionFrame = 0x4C;
// Counts every frame but those a hit's freeze takes
constexpr uint32_t kAge = 0x70;
constexpr uint32_t kHealth = 0x90, kShownHealth = 0xA0, kPower = 0xA8, kGuard = 0xB4;
constexpr int32_t kHealthFull = 14400, kPowerFull = 30000, kPowerStock = 10000, kGuardFull = 12000;
// What it is doing, in bits
constexpr uint32_t kDoing = 0x1BC;
constexpr uint32_t kStanding = 0x1, kCrouching = 0x2, kReeling = 0x8, kDown = 0x10, kThrown = 0x20, kLanding = 0x100, kAttacking = 0x400,
                   kGuarding = 0x800, kRepels = 0x1000000, kGetsUp = 0x4000000, kInAir = 0x40000000;
// The attack out, in bits: what guards it. Neither: standing or crouching
constexpr uint32_t kAttackIs = 0x1C0;
constexpr uint32_t kGuardedCrouching = 0x40, kGuardedEither = 0x80, kGuardedStanding = 0x40000;
// More of what it is doing: 0x1000 while its attack can hit (the game tests it against the other side then)
constexpr uint32_t kDoing2 = 0x1D0, kCanHit = 0x1000;
constexpr uint32_t kMirrored = 0xB6C; // (not 0: its picture and its boxes are the other way round, and it looks left)
constexpr uint32_t kOpponent = 0xBD0;

// --- the boxes ---

// What a side has thrown: a ring for each side, of nodes: the attack's record (a pointer), and at +8 the next node, until the
// ring's own node is met again; the first is at that one's +8
constexpr uint32_t kShots = 0x8C134CB8u, kShotsSize = 0xD4, kShotsEnd = 0xC0, kNodeNext = 0x08;
constexpr int kShotsMost = 64;
// A thrown attack's record: its actions' records (as a fighter's kActions), the action's number and where it is in it; where it
// is (an object, a pointer, and which of its places, 0x200 bytes each, two floats); what guards it (as kAttackIs);
// and what the game asks before it tests it: bit 0 set, not -1, not 0, and 0
constexpr uint32_t kShotActions = 0x14, kShotAction = 0x1C, kShotFrame = 0x20, kShotObject = 0x30, kShotPlace = 0x34, kShotIs = 0x40,
                   kShotMirrored = 0x54, kShotBits = 0x48, kShotLive = 0x38, kShotHits = 0x64, kShotWaits = 0x60;
constexpr uint32_t kObjectPlaces = 0xB0, kPlaceSize = 0x200, kPlaceX = 0x28, kPlaceY = 0x50;
// kActions leads to two tables, each through two pointers: the actions (8 bytes each: their frames, 0x48 bytes each, a pointer),
// and the pictures (8 bytes each: their boxes, a pointer, and how many). A frame's first word is its picture's number. A
// box: left, top, right, bottom (pixels from the position, down positive), and what it is, in bits
constexpr uint32_t kActionTable = 0x04, kPictureTable = 0x08, kFrameSize = 0x48, kBoxSize = 0x54, kBoxIs = 0x10;
constexpr uint32_t kIsPush = 0x01, kIsAttack = 0x02, kIsHurt = 0x04;
constexpr uint32_t kBoxesMost = 24;

// --- the view (floats): its left edge and its top; three copies, the last with its right edge ---

constexpr uint32_t kViewLeft[] = {0x8C196E4Cu, 0x8C196E64u, 0x8C196E98u}, kViewTop = 0x8C196E50u, kViewRight = 0x8C196E9Cu;
constexpr float kViewWidth = 640, kViewHeight = 480, kStageWidth = 1600;

// The game leaves out a square of its picture none of whose corners is on the screen. Two routines say so, for corners 24 bytes
// apart and 16: r4 the corners (at +4 each, x and y); r0 whether one is on it
constexpr uint32_t kSquareSeen[] = {0x8C0B4CC4u, 0x8C0B4D0Cu}, kSquareCorner[] = {24, 16};

// --- the board's settings ---

// The game's own record of them, kept beside the credits: its mark, then bits (1 EVENT MODE, 2 VS CHARACTER CHANGE), then a
// byte each: GAME DIFFICULTY (0 to 4), CPU ROUND and VS ROUND (0 to 4: 1 to 5), ROUND TIME (0 to 4), PRACTICE MODE TIME (0 to 3)
constexpr uint32_t kSettings = 0x8C19E3CCu;
constexpr uint32_t kSettingsMark = 0x62616B61u; // ("akab")
constexpr uint32_t kSetSwitches = 0x0C, kSetDifficulty = 0x10, kSetCpuRounds = 0x11, kSetVersusRounds = 0x12, kSetTime = 0x13,
                   kSetPractice = 0x14;
constexpr uint32_t kSwitchEvent = 1, kSwitchCharacterChange = 2;

// --- names ---

constexpr const char *kButtonNames[6] = {"A", "B", "C", "4", "5", "6"};
constexpr const char *kCharacterNames[] = {"?",       "Murakumo", "Mycale", "Akatsuki", "Sai",      "Fritz", "Kanae", "Elektrosoldat",
                                           "Marilyn", "Anonym",   "Wei",    "Blitztank", "Adler", "Perfecti"};

} // namespace naomicomp::ausfache
