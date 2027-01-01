// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Guilty Gear Isuka (set ggisuka): what is known of its RAM and code, with how it was found (games/ggisuka/PROGRESS.md).
// It is Guilty Gear XX's engine built again (games/ggxx/src/ggxx.h, games/ggxxac/src/ggxxac.h) for four sides: the
// routines that load XX's globals were found here by their instruction words, and what they load read in their place;
// the rest by looking, in a running game, for what does here what it does there.
#pragma once

#include <cstdint>

namespace naomicomp::ggisuka {

// --- the board ---

// Each side's coins, counted by the game itself: credits and coins (16 bits each), and whether Start is taken (a byte: without
// it Start does nothing whatever the credits). 0x8C21CE24, 0x8C21CF30 and 0x8C2734C4 are copies, written from it
constexpr uint32_t kCoins = 0x8C26DCA4u, kCoinsSize = 8;
constexpr uint32_t kCoinsCredits = 2, kCoinsCount = 4, kCoinsMayStart = 6;
constexpr int kSides = 4;

// --- the character select ---

// A player is in on a side (32 bits, 0 for the computer's)
constexpr uint32_t kSideIn = 0x8C226B98u, kSideInSize = 0x1C;
// The screen is up: its step (0 while there is choosing to do) and its countdown in seconds
constexpr uint32_t kSelectStep = 0x8C226CC4u, kSelectClock = 0x8C226CC8u;
constexpr uint32_t kSelectClockFull = 30;
// Done, the colour chosen too (32 bits a side: 0, then -1)
constexpr uint32_t kSideDone = 0x8C226CF8u;
// The stage is set, and its pictures loaded in the same frame, by one routine, with the number in R4 (0x8C08E9DC gives it the stage of the
// last side's character, from a table); kStage has it after
constexpr uint32_t kSetStage = 0x8C028B7Eu, kSetStageCode = 0xE2FFD341u;
constexpr uint32_t kStage = 0x8C0DECA4u;

// --- a round ---

// The phase (a byte): 2 from the frame the clock starts, 3 from the moment the round is decided, 4 after
constexpr uint32_t kRoundPhase = 0x8C21D264u;
constexpr uint8_t kPhaseFought = 2, kPhaseOver = 4;
// The sides still standing (a byte, a bit a side), right from phase 3 on: both of them, a draw
constexpr uint32_t kStanding = 0x8C21DF94u;
// Who plays the match on each side: a person's bytes are 1 (kSideIn stays as it was when a player has lost and gone)
constexpr uint32_t kPeople = 0x8C221EE0u;
// The clock in frames (16 bits): 180 seconds
constexpr uint32_t kClock = 0x8C21DF80u;
constexpr uint16_t kClockFull = 180 * 60;

// The characters' numbers (16 bits a side; Sol 1, as in XX)
constexpr uint32_t kCharacters = 0x8C221E58u;
constexpr const char *kCharacterNames[] = {"?",      "Sol",    "Ky",       "May",    "Millia", "Axl",   "Potemkin", "Chipp",
                                           "Eddie",  "Baiken", "Faust",    "Testament", "Jam", "Anji",  "Johnny",   "Venom",
                                           "Dizzy",  "Slayer", "I-No",     "Zappa",  "Bridget", "Leopaldon"};

// Each side's record
constexpr uint32_t kRecords = 0x8C224BF8u, kRecordSize = 0xF8;
constexpr uint32_t kTension = 0x00;      // 32 bits: 10,000 full
constexpr int32_t kTensionFull = 10000;
constexpr uint32_t kHealth = 0x50;       // 16 bits: 420 full; what the bar shows at +0x52
constexpr uint32_t kShownHealth = 0x52;
constexpr uint16_t kHealthFull = 420;
constexpr uint32_t kComputerPlays = 0x6D; // a byte: 2, the computer plays it
constexpr uint8_t kComputerPlaysIt = 2;
constexpr uint32_t kFramesHit = 0xCC;    // 16 bits: frames since the combo it is taking began; 0 when free
constexpr uint32_t kBurst = 0xD2;        // 16 bits: 15,000 full
constexpr uint16_t kBurstFull = 15000;

// The characters' objects, one after another where this points, and what they throw (the same objects) where the next does
constexpr uint32_t kObjects = 0x8C2246D0u, kOthers = 0x8C2246D4u, kObjectSize = 0x12C;
constexpr uint32_t kOthersMost = 32;
constexpr uint32_t kObjectFlags = 0x00, kObjectLive = 1;
constexpr uint32_t kLooksRight = 0x02;   // a byte. (Only Turn changes it: a character may stand with its back to the other)
constexpr uint32_t kState = 0x0C;        // 16 bits, numbered as Accent Core's
constexpr uint16_t kStateGuardStand = 54, kStateGuardCrouch = 58, kStateGuardAir = 60;
constexpr uint32_t kStateFrame = 0x10;   // 16 bits: frames in it (it stands through a hit's freeze)
constexpr uint32_t kOwnRecord = 0x20;
constexpr uint32_t kDoing = 0x2C;        // 16 bits: 0xC0xx through an attack or stun, 0xC5xx in the air
constexpr uint16_t kDoingLocked = 0xC000, kDoingLockedMask = 0xFF00;
constexpr uint32_t kBoxScaleX = 0x44, kBoxScaleY = 0x46;
constexpr uint32_t kBoxList = 0x48, kBoxExtra = 0x4C, kBoxCount = 0x74;
constexpr uint32_t kPosX = 0xA4, kPosY = 0xA8; // 32 bits, a hundredth of a pixel; y 0 on the ground, less above it
// The attack it is in: how it may be guarded (clear in a low or an overhead)
constexpr uint32_t kAttack = 0xD8;       // 16 bits: 0x2C00 most, 0x2800 crouching Kick, 0x3400 a jumping Slash
constexpr uint16_t kGuardedStanding = 0x0400, kGuardedCrouching = 0x0800;

// A box: x, y from the character's feet, width and height (16 bits each, pixels), then its kind
constexpr uint32_t kBoxSize = 12;
constexpr uint32_t kBoxAttack = 1, kBoxHurt = 2;

// The camera, in hundredths of a pixel: its left edge, top, width and height, and its middle; and the positions it follows
constexpr uint32_t kViewLeft = 0x8C22495Cu, kViewTop = 0x8C224960u, kViewWidth = 0x8C224964u, kViewHeight = 0x8C224968u;
constexpr int32_t kViewDrawnAbove = 4000; // (the picture is drawn from this much above its top: the ground is at line 440)
constexpr uint32_t kViewMiddle = 0x8C22496Cu;
constexpr uint32_t kViewFollows = 0x8C224910u;
constexpr int32_t kStageEdge = 76000, kCorner = 72000, kCornerApart = 16000;

constexpr const char *kButtonNames[6] = {"K", "S", "HS", "P", "Turn", "6"};

// --- the board's settings ---

// As the game starts up it takes them from the board's memory into places of its own, and reads those from then on: the time
// limit (a byte: 99, 120, 180 or 200 seconds), the difficulty (0 to 4, twice), DUEL END and white blood (a word each, 0 or 1).
// Taken once the frames of a second are there (60)
constexpr uint32_t kSetTime = 0x8C178140u, kSetDifficulty = 0x8C221E83u, kSetDuelEnd = 0x8C221F70u, kSetWhiteBlood = 0x8C221F68u;
constexpr uint32_t kSetSecond = 0x8C221E82u;

} // namespace naomicomp::ggisuka
