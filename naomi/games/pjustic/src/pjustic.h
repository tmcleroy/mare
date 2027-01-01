// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Project Justice (set pjustic, Rev B): what is known of its RAM, with how it was found (games/pjustic/PROGRESS.md).
#pragma once

#include <cstdint>

namespace naomicomp::pjustic {

// Player 1's credits (32 bits): 0, 1, 2 with one and two coins in (dumps at those counts). Held at 7, Start leaves
// the attract for the mode select with no coin in
constexpr uint32_t kCredits = 0x0C333EBC;

// --- where the game is (bytes; RAM read every frame from the attract through a versus game's choices, a fight, a
// knock-out and the next round) ---

// The game's step: 1 at the choices and the scenes before a fight, 2 from the round's first frame, 3 from the
// knock-out on; the step in it (in 1: 0 the choices, 1 the loading, 2 to 4 the introduction)
constexpr uint32_t kStep = 0x0C2FA184, kSubStep = 0x0C2FA185;
constexpr uint8_t kStepChoosing = 1, kStepFight = 2, kStepMatchOver = 4;
// The rounds each side has won this match (bytes, player 1's then player 2's): one more some 340 frames after the
// round's knock-out, before the match's end (step 4), 0 again as the next match's first round begins (logged over random
// versus play, 2026-12-27: player 2's went 1, 2 over a match it won two rounds to none, player 1's 1 after the round it
// won in the next; a fighter's health below 0 at each knock-out told who won it)
constexpr uint32_t kRoundsWon = 0x0C2FA1D4;
// 1 while the players have their controls: the game reads the stick and the buttons only then (0C0456B0)
constexpr uint32_t kControlsLive = 0x0C2FA1B2;
// Who is in (bit 0 player 1, bit 1 player 2)
constexpr uint32_t kPlayersIn = 0x0C2FA005;
// 1 while the character choice is up; who has made all three choices (bit 0 player 1, bit 1 player 2); who was chosen
// (three bytes for player 1, a gap, three for player 2; the first is the one who fights, the others the partners)
constexpr uint32_t kChoosing = 0x0C2FA2CE, kChosen = 0x0C2FA2AF, kTeams = 0x0C2FA190;
// The round's clock: 99 as a round begins, counted down by 0C03FB76 (the game shows it only every five seconds)
constexpr uint32_t kClock = 0x0C2FA1BE;
constexpr uint8_t kClockFull = 99;

// The stage, written as the choices end and read as the fight is set up. Held at a number from the choices into the
// introduction, the fight was there: 0 to 10 tried so, a still of each (0 the same picture as 1); from 11 on the board
// stays on the loading screen
constexpr uint32_t kStage = 0x0C2FA1EC;
inline constexpr uint8_t kStageNumbers[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
inline constexpr const char *kStageNames[] = {
    "The cliffs in the rain",  "The plaza under the rainbow", "The station at night",      "The temple in autumn", "The cafe",
    "Under the rails at dusk", "The stadium",                 "The school with cherry trees", "The classroom",        "The hangar"};
static_assert(sizeof(kStageNumbers) == sizeof(kStageNames) / sizeof(kStageNames[0]));

// --- the fighters ---

// A fighter's record: player 1's, player 2's, then the four partners' (player 1's first)
constexpr uint32_t kFighters = 0x0C2FF520, kFighterSize = 0x500;
constexpr int kFighterCount = 6;
inline constexpr uint32_t Fighter(int n) {
    return kFighters + static_cast<uint32_t>(n) * kFighterSize;
}
constexpr uint32_t kInUse = 0x00, kFighting = 0x01; // bytes: in use, and fighting (a partner only while it is called)
// What it does (a byte: 0 nothing, 1 what it was told, 7 reeling from a hit or a guarded one until it can act, 0B held by
// a throw or a team attack) and the steps in it (lying on the floor: 7, 2, 1)
constexpr uint32_t kState = 0x04, kStateStep = 0x05, kStateStep2 = 0x06;
constexpr uint8_t kStateReeling = 7, kStateHeld = 0x0B, kStepDown = 2, kStep2Lies = 1;
// Where it stands (floats: across, up, along the line between the two), about the middle between them: the arena has no
// walls, the game moves its middle instead (0C2F4E6C, 7,700 and going after 2,000 frames' walk one way). A round
// begins at -120 and 120 along (or across, at the station). The turn (0x8000 half a turn): 0 looks along +
constexpr uint32_t kAcross = 0xEC, kUp = 0xF0, kAlong = 0xF4, kTurn = 0xE4;
// How large it is: the scale of its volumes' radii and heights (floats, 0.94 to 1.12 seen)
constexpr uint32_t kWidthScale = 0xF8, kHeightScale = 0xFC;
// Its bones (pointers, by number), and where a bone is in what each points at (three floats)
constexpr uint32_t kBones = 0x160, kBonePlace = 0x70;
constexpr uint32_t kHealth = 0x252; // word, 200 full
constexpr uint16_t kHealthFull = 200;
// Byte: 0 standing, 1 crouching, 2 in the air, 3 down
constexpr uint32_t kStance = 0x26C;
constexpr uint8_t kStanceAir = 2;
// Byte, the frame it was hit on: 1 by an attack, 2, 5 or 6 by a thing thrown, 4 both at once (cleared as the next
// frame's hits are tested, 0C0D8F6C)
constexpr uint32_t kHitBy = 0x272;
constexpr uint32_t kLooksLeft = 0x273; // byte: 1 looking left on the screen (worked out from the turn and the camera, 0C0BBB48)
// Long, a bit each: in an attack; reeling; throwing or in a team attack; held by one; the attack out has landed; the last
// hit was guarded (until it can act)
constexpr uint32_t kFlags = 0x274;
constexpr uint32_t kFlagAttack = 0x01, kFlagHolds = 0x20, kFlagHeld = 0x40, kFlagLanded = 0x40000, kFlagGuarded = 0x8000;
constexpr uint32_t kOpponent = 0x29C; // long: the other fighter's record
// The attack out, a row of bytes: the frames before it can hit (counted down), the ones it can (counted down), what
// it takes off, the frames after, then how it can be guarded (40: not standing, 80: not crouching)
constexpr uint32_t kAttack = 0x2D8, kAttackBefore = 0, kAttackGuard = 5;
constexpr uint8_t kNotStanding = 0x40, kNotCrouching = 0x80;
constexpr uint32_t kHitStop = 0x302, kHitStopNext = 0x303; // bytes: frames it stands frozen while a hit lands
constexpr uint32_t kCanHit = 0x317; // byte: 1 before an attack can hit, 2 on the frames it can (a missed LP: 2)
constexpr uint8_t kCanHitNow = 2;
constexpr uint32_t kUntouchable = 0x31A; // word: frames nothing hits it
constexpr uint32_t kGauge = 0x31D;       // byte: the gauge's level (3 as a match begins; a team attack takes 2; 5 shows MAX)
constexpr uint8_t kGaugeFull = 5;

// --- what the game tests for a hit (0C0D9124, 0C0D92C0) ---
//
// Upright cylinders about bones, each four words: how wide (the radius), how far up and down from the bone, and the bone's
// number. Two that overlap from above and in height touch. A fighter's attack has two (none: a radius of 0); its
// body eight, whose bones are the game's list, some left out in some poses (a list for each)
constexpr uint32_t kVolumeSize = 8;
constexpr uint32_t kAttackVolumes = 0x32C;
constexpr int kAttackVolumeCount = 2, kBodyVolumeCount = 8;
constexpr uint32_t kCharacterData = 0x2C4, kBodyVolumes = 0x0C; // (long: the character's data, a list's address in it)
constexpr uint32_t kBodyBones = 0x0C1CC51F, kLeftOut = 0x0C1CC540, kLeftOutSet = 0x31E;
// The things thrown: a list (the first's address here, the next's in each), in use, whose, spent, ready, where, a volume
// of their own, and flags (8: hits no one)
constexpr uint32_t kThrown = 0x0C2F2D48;
constexpr uint32_t kThrownOwner = 0x08, kThrownNext = 0x10, kThrownReady = 0x0B, kThrownSpent = 0x1E, kThrownPlace = 0x30,
                   kThrownFlags = 0x6C, kThrownVolume = 0x74;
constexpr uint8_t kThrownIsReady = 2, kThrownHarmless = 0x08;

// --- the camera ---

// The view (four rows of four floats; the world's x is the fight's along, its z the fight's across turned about) and the
// projection (41 degrees high). Batsu's and Akira's bones put through both lay on their joints in the picture of the step
constexpr uint32_t kView = 0x0C301444, kProjection = 0x0C32DF80;

// --- the computer player ---

// A record for each player: its first byte 1 has the computer play that side (the game then leaves the side's
// controls unread, 0C0456D8). Set on player 2 in a two-player fight: it came and fought
constexpr uint32_t kComputer = 0x0C301320, kComputerSize = 0x80;
// How well it plays, 0 to 23 (byte: a row of 13 chances each, 0C1CF3F4, taken up every frame, 0C0DF5CC)
constexpr uint32_t kComputerLevel = 0x0C2FA1B8;

// Who each number is (the game's own list of names, 0C17F0C8 on, in this order)
inline constexpr const char *kCharacterNames[] = {
    "None", "Batsu", "Hinata", "Kyosuke", "Shoma", "Natsu", "Roberto", "Roy",   "Tiffany",       "Boman", "Edge",   "Akira", "Gan",
    "Hideo", "Kyoko", "Kurow", "Hyo",     "Powered Akira", "Iincho", "Daigo", "Hayato", "Ran", "Nagare", "Zaki",   "Momo",  "Yurika"};
// The game's short names for the buttons, in JVS order (3 and 6 do nothing)
inline constexpr const char *kButtonNames[6] = {"LP", "HP", "B3", "LK", "HK", "B6"};

} // namespace naomicomp::pjustic
