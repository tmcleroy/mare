// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The Rumble Fish 2's RAM, as found (games/rumblef2/PROGRESS.md says how): most of it by lining this program's routines up
// with The Rumble Fish's (games/rumblef/src/rumblef.h), whose engine it is
#pragma once

#include <cstdint>

namespace naomicomp::rumblef2 {

// --- where the game is ---

// The scenes' record (0x8C390F4C, handed out by 0x8C032A10): the scene now (16 bits; a table of 33 at 0x8C0A4528, 48
// bytes each), the scene to go to next (16 bits, -1 none chosen), and how far that is (32 bits: 0 settled). The table's order,
// each seen on the way: 1 the Atomiswave logo, 2 Dimps', 3 the opening, 4-7 the attract show, 8 the title, 9 on the way to
// 10 the character select, 12 the match's names, 13 the match made, 14 a round's introduction, 15 the fight, 16 a KO,
// 17 time up, 18 the match over, 32 a challenger
constexpr uint32_t kScene = 0x8C390F58u, kSceneNext = 0x8C390F64u, kSceneMoving = 0x8C390F68u;
constexpr int kSceneBoot = 0, kSceneDimps = 2, kSceneOpening = 3, kSceneTitle = 8, kSceneHowTo = 9, kSceneSelect = 10,
              kSceneRound = 14, kSceneFight = 15, kSceneTimeUp = 17, kSceneOver = 18, kSceneWinner = 20;

// Where the program waits for the next frame
constexpr uint32_t kFrameWait = 0x8C1EE918u;

// The game's own record (0x8C3A5950, handed out by 0x8C037DA2)
constexpr uint32_t kGame = 0x8C3A5950u;
// - who is in (32 bits: bit 0 player 1, bit 1 player 2)
constexpr uint32_t kPlayersIn = kGame + 0x04;
// - what is played (32 bits: 0 a game against the computer, 1 two players against each other)
constexpr uint32_t kVersus = kGame + 0x0C;
// - the stage (32 bits, 0 to 8; set as the players come in, read as the match is made)
constexpr uint32_t kStage = kGame + 0x158;
// - the rounds each side has won (32 bits a side)
constexpr uint32_t kRoundsWon = kGame + 0x160;
// - the characters each player has opened (32 bits a side, a bit a character by its number): the character select shows
//   Greed (9), Hazama (11) and Beatrice (15) only with their bits set on either side (0x8C06B4FC, 0x8C06B536, 0x8C06B570)
constexpr uint32_t kOpened = kGame + 0x364, kHidden = 1u << 9 | 1u << 11 | 1u << 15;
// - the board's language (32 bits: 0 Japanese, 1 English), then the test menu's game settings as they are used: the game's level
//   (0 to 7), which of the clock's lengths a match against the game and one between two players have, and the rounds each takes
constexpr uint32_t kSettingLanguage = kGame + 0x3CC;
constexpr uint32_t kSettingLevel = kGame + 0x3D0, kSettingTime = kGame + 0x3D4, kSettingVersusTime = kGame + 0x3D8;
constexpr uint32_t kRoundsToWin = kGame + 0x3DC, kVersusRoundsToWin = kGame + 0x3E0;

// The credits (16 bits, the coin library's own): one more for a coin, one less for a Start
constexpr uint32_t kCredits = 0x8C3C3900u;

// The character select: a pointer to its work (the character each player has chosen from +0x14, 32 bits a side, -1 not yet), and
// one to its clock's (the frames left at +0x0C, from 30 seconds)
constexpr uint32_t kSelectWork = 0x8C0B47D8u, kSelectChosen = 0x14, kSelectClock = 0x8C0B47CCu, kSelectLeft = 0x0C;
constexpr uint32_t kSelectTime = 30 * 60;
// - the character under player 1's cursor (32 bits, by its number; 0x8C06B4FC's screen takes it on LP)
constexpr uint32_t kSelectUnder = 0x58;

// --- the match ---

// A pointer to the match's record (0 with none): its state (32 bits) and the clock's frames left (32 bits, 60 a second)
constexpr uint32_t kMatch = 0x8C0B2F80u;
// - its state: bit 0 the players have their controls, bit 1 the clock runs; and the view's middle across the stage (a float)
constexpr uint32_t kMatchState = 0x04, kMatchClock = 0x08, kControls = 1, kClockRuns = 2, kMatchView = 0x58;
// The clock's lengths, in frames (a table of four: 45, 60, 75 and 99 seconds)
constexpr uint32_t kTimes = 0x8C0B2F9Cu;
// The fighters and what they have thrown: a pointer to a list of pointers from +4, player 1's fighter first, then player 2's
constexpr uint32_t kObjects = 0x8C0B3108u, kObjectList = 4;
constexpr int kObjectCount = 26;

// --- a fighter (the list's records): The Rumble Fish's, each word some bytes further on ---

constexpr uint32_t kState = 0x00;
// (it looks right; the game's computer player works it, 0x8C03E5E4: the first game's numbers are others; reeling from a hit, being down and getting up too; reeling from a hit on its guard)
constexpr uint32_t kStateRight = 0x04000000, kStateComputer = 0x08000000, kStateHit = 0x40, kStateGuard = 0x100;
// (caught by a throw, until its first hit: a throw of its own in the first four frames or so gets it out)
constexpr uint32_t kStateCaught = 0x8000;
constexpr uint32_t kAcross = 0x18, kUp = 0x1C, kAcrossBefore = 0x28, kUpBefore = 0x2C;
constexpr uint32_t kOther = 0x98, kFrameNow = 0xB8, kFrameLast = 0xBC, kStep = 0xC0, kSide = 0xDC;
constexpr uint32_t kCharacter = 0xE8, kHealth = 0xF0, kWork = 0x134, kReels = 0x138;
constexpr float kHealthFull = 400, kStart = 190, kWall = 600, kViewEnd = 330;
// (kReels: the frames it still reels for, 32 bits, counted down; the frames it stands still for before that, 16 bits)
constexpr uint32_t kFreeze = 0x16C;
// Its own work's: its guard (a float: 300 full), its balance (a float: 256 full; emptied it is stunned), its Offense and Defense
// gauges (floats: 256 a part, three parts), and the frames it is still stunned for (16 bits)
constexpr uint32_t kGuard = 0x18, kBalance = 0x1C, kOffense = 0x30, kDefense = 0x34, kStunned = 0x5E;
constexpr float kGuardFull = 300, kBalanceFull = 256, kGaugeFull = 768;

// --- a step of a move (0x118 bytes, its fighter's kStep) ---

// Its kind (16 bits): 0 standing, 1-3 crouching, 6 and 7 walking, 8 a dash, 9-14 a jump, 15 a dash back, 16 the dodge, 17-19
// guarding, 22 and 23 reeling, 24 and 25 reeling from a hit on the guard, 26 down and getting up, 29 caught by a throw and a
// throw, 30 on the attacks. (The Rumble Fish's, with three more before the reeling)
constexpr uint32_t kStepKind = 0x06;
constexpr uint16_t kKindJump = 9, kKindDashBack = 15, kKindDodge = 16, kKindGuardAir = 21;
// How its attack has to be guarded (16 bits): 0 either way, 1 standing, 2 crouching, 3 it cannot be; and how strong it is (16
// bits, 0: none). Known from the move's first frame
constexpr uint32_t kStepGuard = 0x20, kStepStrength = 0x22;
constexpr uint16_t kGuardHigh = 1;

// How it stands (16 bits): 0 up, 1 crouching, 3 in the air
constexpr uint32_t kStepStance = 0x08;
constexpr uint16_t kStanceCrouch = 1, kStanceAir = 3;

// --- the boxes the game tests ---

// Its state's bits of a thing no box of which is tested (0x8C041730): the pictures a dash leaves behind it among them
constexpr uint32_t kStateUntouched = 0x40000002;
// Every fighter and thing thrown is drawn from parts, and what was last drawn keeps the boxes of its pictures: a pointer to it
// (0 for a thing of one picture, whose own is at kPicture), with a count and 40 bytes each. 0x8C04C08C counts a thing's
// boxes and 0x8C04C0B4 works one out (its kind, its middle, half its width and height, its angle), 0x8C03E3F8 taking
// it from the picture's pixels to the stage: VolumesOf in game.cpp is that routine, left in pixels
constexpr uint32_t kPicture = 0xA4, kDrawn = 0xAC, kDrawnCount = 0x19C, kDrawnFirst = 0x1A0, kDrawnSize = 40;
// - one of them: whether it is a box (32 bits: 1), its kind (32 bits), the point it turns round, two corners from that point
//   (floats, in the 640 x 480 picture's pixels) and its angle (32 bits, 65,536 a turn)
constexpr uint32_t kBoxIs = 4, kBoxKind = 8, kBoxAcross = 12, kBoxDown = 16, kBoxCorners = 20, kBoxTurn = 36;
constexpr int kBoxesMost = 96;
// - the attacks' kinds: from 18 on (0x8C041824)
constexpr int kKindAttackBox = 18;
// - a thing of one picture: its scales (floats), its angle, its flips, and its boxes: a list whose count is at +0x14 and
//   pointers from +0x18, each to five words (kind, across, down, half the width and the height)
constexpr uint32_t kPictureWide = 0x0C, kPictureHigh = 0x10, kPictureTurn = 0x14, kPictureFlips = 0x18, kPictureCells = 0x38;
constexpr uint32_t kFlipUp = 8, kStepTurns = 0x14, kStepTurned = 8;
constexpr uint32_t kCellsCount = 0x14, kCellsFirst = 0x18;
// - the box that keeps the fighters apart (0x8C0422C4): half the width and the height, standing and crouching, in the
//   character's numbers (its work's pointer to its data, there a pointer at +0x14)
constexpr uint32_t kWorkData = 0x2C8, kDataNumbers = 0x14, kPushStanding = 0x30, kPushCrouching = 0x38;
// - the view's height over the stage (a float beside kMatchView)
constexpr uint32_t kMatchViewUp = 0x5C;
// - what the places in the stage are multiplied by as the view draws near (a float: 1.12 with the fighters close, 1 far apart)
constexpr uint32_t kMatchNear = 0x68;

// --- the animations (the model viewer: model.cpp says how found) ---

// The fighter's: the frame (a float), the motion's length and the frame before (floats); its pose is at kDrawn
constexpr uint32_t kFrame = 0xB4, kMotionEnd = 0xB8, kFramePast = 0xBC;
// - the pose's: posed (32 bits, 0: to be), the motion, the parts' cache (60 bytes each) and the bank
constexpr uint32_t kPosePosed = 0x38, kPoseMotion = 0x3C, kPoseCache = 0x48, kPoseCacheSize = 60, kPoseBank = 0x4C;
// - the bank's parts, motions and table (a pointer a motion); a motion's record has its length in frames
constexpr uint32_t kBankParts = 0x08, kBankMotions = 0x0C, kBankTable = 0x1C, kMotionLength = 4;
// - the steps (kWorkData's data): their count and where they are; a step's motion (16 bits, +0) and speed (a float)
constexpr uint32_t kDataStepCount = 0x1C, kDataSteps = 0x20, kStepSize = 0x118, kStepSpeed = 0x0C;
// (under the floor, where player 2 is held: at -3000 the game still draws its shadow, grown, on the stage behind)
constexpr float kAway = -20000;

// --- the game's computer player ---

// Each side's work, 52 bytes from here: how its script goes on (32 bits), the script (a pointer at +8), its level (a byte:
// 0 to 7), and its character's scripts (pointers: those in use, those of the start, and more), read from the cartridge
// for every fighter as the match is made, a player's too (0x8C0506C0). 0x8C0507DC makes it as a round begins, for a fighter
// with kStateComputer; the fight's every frame asks that state who works a fighter, so either may take over at any moment
constexpr uint32_t kComputer = 0x8C3A93A4u, kComputerSize = 52, kComputerScript = 0x08, kComputerLevel = 0x0C;
constexpr uint32_t kComputerScripts = 0x28, kComputerStart = 0x2C, kComputerMore = 0x30;
// - its scripts: a pointer at +0x18 to a list of pointers, the first the one it begins with; a script's flags (16 bits)
constexpr uint32_t kScriptsList = 0x18, kScriptFlags = 2;
constexpr uint16_t kScriptAtOnce = 0x4000;
// The level by the setting (eight of them, nine bytes each) and the match the other side is at (32 bits, its progress from
// kProgress, a side's kProgressSize bytes); what a level multiplies (two tables of eight floats, into the fighter's work)
constexpr uint32_t kLevels = 0x8C0A7494u, kLevelHandicaps[2] = {0x8C0A7648u, 0x8C0A7668u}, kHandicaps = 0x50;
constexpr uint32_t kProgress = kGame + 0x1A4, kProgressSize = 0xE0, kProgressMatch = 4;

// The characters, by their number (kCharacter; the order of the program's own list of names)
inline constexpr const char *kCharacters[] = {"Zen", "Hikari", "Typhon", "Garnet", "Orville", "Boyd", "Viren", "Kaya", "Aran", "Greed", "Sheryl", "Hazama", "Mito", "Bazoo", "Lud", "Beatrice"};

inline constexpr const char *kStages[] = {"Factory", "Ruins", "Downtown", "Wharf", "Laboratory", "Uptown", "Arena", "Foundry", "Tower"};
inline constexpr const char *kButtonNames[6] = {"LP", "SP", "D", "LK", "SK", ""};

// The buttons (the JVS bits)
constexpr uint16_t kLP = 0x0200, kSP = 0x0100, kD = 0x0080, kLK = 0x0040, kSK = 0x0020;

} // namespace naomicomp::rumblef2

namespace naomicomp::model {
struct Description;
}

namespace naomicomp::rumblef2 {

// The model viewer's facts (model.cpp)
const model::Description &Viewer();

} // namespace naomicomp::rumblef2
