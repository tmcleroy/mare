// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Melty Blood Actress Again's RAM, as far as it is known (games/mbaa/PROGRESS.md says how each was found)
#pragma once

#include <cstddef>
#include <cstdint>

namespace naomicomp::mbaa {

// The credits (32 bits): the BIOS's coin library's credit state, which this game keeps at 0x8C9287CC (docs/BIOS.md; +0x10
// the common credits). 4 after four coins, one less at each Start
constexpr uint32_t kCredits = 0x8C9287DCu;

// The fighters: four records (two sides; the other two for the characters who fight in pairs, not seen in use), all zero
// outside a fight
constexpr uint32_t kFighters = 0x8C217980u, kFighterSize = 0xAF4;
constexpr uint32_t kFighterCount = 4;
constexpr uint32_t kInUse = 0x00;
// 1: the computer plays it (a byte: 0 for a person's, in a match against the computer and in a two-player one). Made 0
// in a fight, the side answers to its player's controls at once
constexpr uint32_t kByComputer = 0x06;
// - the action's number (16 bits), common to the characters as far as seen: 0 standing, 1 to 9 the normals (A, B, C
//   standing, crouching, jumping), 10 to 39 moving, guarding and being hit, 40 on the rest (0x41 the shield, 0x64 a
//   special, 0x104 E's throw)
constexpr uint32_t kAction = 0x10;
constexpr uint16_t kActionMoving = 10, kActionMoves = 40;
// - 1 while the side is its own master, 0 through hit stun and guard stun (32 bits); and 1 through guard stun alone
constexpr uint32_t kFree = 0x64, kGuardStun = 0xD4;
// - health, and the red health it can come back to (32 bits each: 11,400 full)
constexpr uint32_t kHealth = 0xBC, kRedHealth = 0xC0;
constexpr int32_t kHealthFull = 11400;
// - the guard gauge (a float: 6,000 full for Crescent Moon's Sion, what it is in a round's first seconds)
constexpr uint32_t kGuard = 0xC4;
// - the magic circuit, in hundredths of a percent (32 bits: 10,000 is the 100.0% a round begins with)
constexpr uint32_t kCircuit = 0xDC;
// - the position: 128 to a pixel of the 640 x 480 picture; x 0 the stage's middle (-65,536 and 65,536 its ends), y 0 the
//   ground and less above it; and x as it was the frame before
constexpr uint32_t kPosX = 0x100, kPosY = 0x104, kLastX = 0x10C;
constexpr int32_t kUnit = 128, kStageEnd = 65536;
// - the frames left of a hit's freeze (16 bits; both sides' as an attack connects)
constexpr uint32_t kFreeze = 0x16A;
// - 1 while the side faces left (a byte)
constexpr uint32_t kFacingLeft = 0x30C;
// - the action's record, the current animation frame's, and the attack that can hit now (0 when none can): pointers
constexpr uint32_t kActionRecord = 0x314, kFrame = 0x318, kAttack = 0x31C;
// - 1 while an action that is a move goes on (16 bits; also for one frame as any action begins)
constexpr uint32_t kInMove = 0x3DC;

// An action's record: +0x48 its first attack (a pointer; 0 when it has none)
constexpr uint32_t kActionAttacks = 0x48;
// An attack: its first byte says how it can be guarded (1 standing, 2 in the air, 4 crouching: 5 a standing A, 4 a
// crouching B, 3 a jumping B, 0 a throw)
constexpr uint8_t kGuardStanding = 1, kGuardCrouching = 4;
// An animation frame (0x54 bytes): how many boxes (a byte each: body boxes, the first of them the one that keeps the
// sides apart; attack boxes) and the lists of pointers to them. A box is four 16-bit numbers, left, top, right and
// bottom from the fighter's position, facing right, two pixels of the 640 x 480 picture each
constexpr uint32_t kBodyCount = 0x42, kAttackCount = 0x43, kBodyBoxes = 0x4C, kAttackBoxes = 0x50;
constexpr float kBoxPixels = 2;

// Projectiles and effects: entries of 0x33C bytes laid out as a fighter from +8 on; the first word says in use
constexpr uint32_t kEffects = 0x8C289E84u, kEffectSize = 0x33C, kEffectFields = 8;
constexpr uint32_t kEffectsRead = 256; // (how many are looked at: the list's own length is not known)

// The round's clock: 48 to each second the screen shows (4,752 as 99 begins)
constexpr uint32_t kClock = 0x8C462548u;
constexpr int32_t kClockFull = 99 * 48;

// The rounds each side has won in the match (16 bits each, player 1's then player 2's, beside the clock): one more for
// a round's winner 150 to 225 frames after its KO, as its result is shown; kept through the match's end and cleared
// some 500 frames into the next match (its fighters already in use). Found from RAM dumps before and after each KO of
// a two-player match (seed 5 of a random two-player run: player 2's went 1 and 2 with player 1 knocked out twice; in
// the next match player 2's 1, then player 1's 1 and 2) and the shots at those frames (the round marks by the names)
constexpr uint32_t kRoundsWon = 0x8C462560u;

// The camera: the stage's point in the middle of the picture, in the fighters' units: x (three copies) and y
constexpr uint32_t kCameraX[] = {0x8C21F630u, 0x8C21F63Cu, 0x8C21F654u};
constexpr uint32_t kCameraY = 0x8C21F634u;
constexpr int32_t kCameraEnd = 26624;
constexpr float kPictureWidth = 640, kPictureHeight = 480;
// (where the ground is in the picture with the camera's y 0)
constexpr float kGround = 432;

// The select screen: an entry a player, where it is in its choices (a byte: 0 before the screen, 0xFF not joined, 1 the
// character, 2 the style, 3 the colour, 0xF0 all made); they stay so through the fight
constexpr uint32_t kSelectStep = 0x8C288424u, kSelectStride = 0x34;
constexpr uint8_t kStepCharacter = 1, kStepColour = 3, kStepDone = 0xF0;
// Its clock (16 bits): 60 to each second shown, 1,200 as the screen opens
constexpr uint32_t kSelectClock = 0x8C288B7Cu;
constexpr int16_t kSelectClockFull = 1200;

// --- the model viewer (model.cpp) ---
// A select entry from here: +0 the character under the cursor (32 bits, the game's number), +0x14 its style (32 bits: 0
// Crescent, 1 Full, 2 Half), +0x28 the step (kSelectStep). Found by moving the cursor and dumping RAM; a number written
// there is the one the round is played with (each from 0 to 47 tried, with the name shown and a round begun)
constexpr uint32_t kSelectEntry = 0x8C2883FCu, kSelectCharacter = 0x00, kSelectStyle = 0x14;
// A fighter's: the frame's place in its action (32 bits) and how long it has been shown (32 bits). The game makes the
// action's record and frame (+0x314, +0x318) from the action and this place each frame, and steps neither while the
// hit's freeze (kFreeze) goes on
constexpr uint32_t kFrameIndex = 0x14, kFrameElapsed = 0x1C;
// A fighter's +0x334: its character's data, and +0x314: the record of the action it is in. In the data are tables of
// actions, each after the words 0x1000004, 1, the table's address, 4, and how many it has places for (a place is 0 where
// there is no such action). The character's own has 1000 and names the record the fighter holds: within the first 0x800
// bytes for most, +0xB1164 for Miyako and +0x10A8C4 for Dust of Osiris, who have others of 1000 before it
constexpr uint32_t kCharacterData = 0x334, kRecord = 0x314, kActionTableMark = 0x1000004u, kActionPlaces = 1000,
                   kActionMarkWithin = 0x200000;
// An action's record +0x30: its frames (+4 where they are, +8 how many bytes each, 0x54, +12 how many). A frame +0x0C:
// for how many frames of the game it is shown (16 bits)
constexpr uint32_t kActionFrames = 0x30, kFrameBytes = 0x54, kFrameTime = 0x0C;
// A frame +0x04 and +0x08: the picture's offset across and down, in pixels; +0x18: its colour, the top byte the way it is
// blended (0: solid); +0x1C: for a blended one, how solid. Found in the actions the viewer's check drew nothing of:
// blended with 0 or 1 (of 255), or moved 512, 640 or 999 pixels away (the screen is 640 x 480, the character in the
// middle)
constexpr uint32_t kFrameX = 0x04, kFrameY = 0x08, kFrameBlend = 0x18, kFrameAlpha = 0x1C;
constexpr int kOffScreen = 500;

} // namespace naomicomp::mbaa

namespace naomicomp {
class Naomi;
}
namespace naomicomp::colours {
struct Description;
}
namespace naomicomp::model {
struct Description;
}

namespace naomicomp::mbaa {
const model::Description &Viewer();     // the model viewer's facts (model.cpp)
const colours::Description &Colours();  // the colour editor's facts (model.cpp)
void OnBoardColours(Naomi &naomi);      // hooks PVPL upload to cache all 31 color sets (model.cpp)
} // namespace naomicomp::mbaa
