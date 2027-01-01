// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The Rumble Fish's RAM, as found (games/rumblef/PROGRESS.md says how)
#pragma once

#include <cstdint>

namespace naomicomp::rumblef {

// --- where the game is ---

// The scenes' record (0x8C29E1DC, handed out by 0x8C01F2B2): the scene now (16 bits; a table of 35 at 0x8C093980, 44
// bytes each: the routines that set it up, run it and end it, and the scenes it may go on to), the scene to go to
// next (16 bits, -1 none chosen), and how far that is (32 bits: 0 settled, 1 asked for, 2 and 3 on the way). The table's
// order, each seen on the way: 1 the Atomiswave logo, 2 the opening, 3-7 the attract show, 8 the title, 9 and 10 how to
// play, 11 the character select, 12 a character's profile, 13 the map, 15 and 16 the match's names, 17 a round's
// introduction, 18 the fight, 19 a KO, 20 time up, 21 the match over, 22 the winner, 32 a challenger, 34 Dimps' logo
constexpr uint32_t kScene = 0x8C29E1E8u, kSceneNext = 0x8C29E1F4u, kSceneMoving = 0x8C29E1F8u;
constexpr int kSceneBoot = 0, kSceneOpening = 2, kSceneTitle = 8, kSceneHowTo = 9, kSceneHowToEnd = 10, kSceneSelect = 11,
              kSceneRound = 17, kSceneFight = 18, kSceneTimeUp = 20, kSceneOver = 21, kSceneWinner = 22, kSceneDimps = 34;

// Where the program waits for the next frame: a loop that reads the same few words round and round and calls an empty routine
constexpr uint32_t kFrameWait = 0x8C1FD298u;

// The game's own record (0x8C3E3224, handed out by 0x8C02EB1A)
constexpr uint32_t kGame = 0x8C3E3224u;
// - who is in (32 bits: bit 0 player 1, bit 1 player 2), and whether two players play each other (1) or one the game (0)
constexpr uint32_t kPlayersIn = kGame + 0x04, kVersus = kGame + 0x0C;
// - the stage (32 bits, 0 to 7: kStages; set as the players come in, read as the match is made)
constexpr uint32_t kStage = kGame + 0x12C;
inline constexpr const char *kStages[] = {"Factory", "Ruins", "Downtown", "Wharf", "Tunnel", "Uptown", "Arena", "Greed's stage"};
// - who won the round just over (32 bits: 0 player 1, 1 player 2, -1 a draw)
constexpr uint32_t kRoundWinner = kGame + 0x13C;
// - the rounds each side has won (32 bits a side; a draw is one for each: 0x8C02EF94 counts them as the KO's or time up's
//   scene ends) and how many a match against the game and one between two players take
constexpr uint32_t kRoundsWon = kGame + 0x134, kRoundsToWin = kGame + 0x1DC, kVersusRoundsToWin = kGame + 0x1E0;
// - each side's way through the game: 44 bytes a side, the match it is at (32 bits) at +4
constexpr uint32_t kProgress = kGame + 0x140, kProgressSize = 44, kProgressMatch = 4;
// - the board's language (32 bits: 0 Japanese, 1 English)
constexpr uint32_t kSettingLanguage = kGame + 0x1CC;
// - the test menu's game settings as they are used: the game's level (0 to 7), and which of the clock's lengths a match
//   against the game and one between two players have
constexpr uint32_t kSettingLevel = kGame + 0x1D0, kSettingTime = kGame + 0x1D4, kSettingVersusTime = kGame + 0x1D8;
// The clock's lengths, in frames (a table of three: 45, 60 and 90 seconds)
constexpr uint32_t kTimes = 0x8C0A183Cu;

// The credits (16 bits, the coin library's own): one more for a coin, one less for a Start
constexpr uint32_t kCredits = 0x8C408140u;

// The character select: who has chosen (32 bits: bit 0 player 1, bit 1 player 2; set to 0 as the screen is made), the last
// character the cursor goes to (32 bits: 8, or 9 with the test menu's password: Greed, after Aran), and the pointer to
// the work of the screens' clock, whose frames left are at +0x7A04 (from 30 seconds: 0x8C04FDEC sets it)
constexpr uint32_t kChosen = 0x8C3E536Cu, kLastCharacter = 0x8C3E5404u, kClockWork = 0x8C0A29E0u, kClockLeft = 0x7A04;
constexpr uint32_t kGreed = 9, kSelectTime = 30 * 60;

// --- the match ---

// A pointer to the match's record (0 with none):
constexpr uint32_t kMatch = 0x8C0A1820u;
// - its state (32 bits): bit 0 the players have their controls, bit 1 the clock runs, 0x4000 the round is over
constexpr uint32_t kMatchState = 0x04, kControls = 1, kRoundOver = 0x4000;
// - the clock's frames left (32 bits, 60 a second)
constexpr uint32_t kMatchClock = 0x08;
// - the view's middle across the stage (a float: 0 in the stage's middle, 330 either way at its ends)
constexpr uint32_t kMatchView = 0x38;
constexpr float kViewEnd = 330;

// The fighters and what they have thrown: a pointer to a list of 26 pointers from +4 (0 where there is none), player 1's
// fighter first, then player 2's
constexpr uint32_t kObjects = 0x8C0A193Cu, kObjectList = 4;
constexpr int kObjectCount = 26;

// --- a fighter (or something thrown): the list's records ---

// Its state (32 bits): it looks right; the game's computer player works it; reeling from a hit (being down and getting
// up too); reeling from a hit on its guard
constexpr uint32_t kState = 0x00;
constexpr uint32_t kStateRight = 0x08000000, kStateComputer = 0x10000000, kStateHit = 0x40, kStateGuard = 0x100;
// Where it stands (floats: across, 0 the stage's middle, 600 either way its walls; up, 70 on the ground), and the same
// a frame ago
constexpr uint32_t kAcross = 0x08, kUp = 0x0C, kAcrossBefore = 0x14, kUpBefore = 0x18;
constexpr float kWall = 600, kGround = 70, kStart = 190;
// The other fighter (a pointer)
constexpr uint32_t kOther = 0x74;
// The frames it still reels for from a hit or a guarded one (a float), and the frames it stands still for before that, as a
// hit lands (16 bits). On the last frame it is held the first is 0: a button pressed the frame after acts at once
constexpr uint32_t kReels = 0x104, kFreeze = 0x128;
// How far its animation is, and its last frame (floats)
constexpr uint32_t kFrameNow = 0x98, kFrameLast = 0x9C;
// What it is doing: a pointer to a step of its character's table of moves, 0x118 bytes each (below)
constexpr uint32_t kStep = 0xA0;
// Whose it is (32 bits: 0 player 1's, 1 player 2's)
constexpr uint32_t kSide = 0xBC;
// Its character (a byte, in the select screen's order)
constexpr uint32_t kCharacter = 0xC8;
inline constexpr const char *kCharacters[] = {"Zen", "Hikari", "Typhon", "Garnet", "Orville", "Boyd", "Viren", "Kaya", "Aran", "Greed"};
// Its health (a float: 400 full; below 0 it is beaten)
constexpr uint32_t kHealth = 0xCC;
constexpr float kHealthFull = 400;
// A pointer to its own work:
constexpr uint32_t kWork = 0x100;
// - its guard (a float: 300 full; a guarded hit takes from it, at 0 the guard is crushed), what a hit leaves of its balance
//   (a float: 256 full; below 0 it is stunned), its Offense and Defense gauges (floats: 256 full; both full are Critical)
constexpr uint32_t kGuard = 0x18, kBalance = 0x1C, kOffense = 0x24, kDefense = 0x28;
constexpr float kGuardFull = 300, kBalanceFull = 256, kGaugeFull = 256;
// - the frames it is still stunned for (16 bits; one less a frame, and three more on a frame something is pressed:
//   0x8C03F1F2)
constexpr uint32_t kStunned = 0x4C;
// - what the computer's level multiplies (two floats: 1 for a person)
constexpr uint32_t kHandicaps = 0x40;

// --- a step of a move ---

// Its kind (16 bits): what every character has at the same numbers. 0-5 standing, crouching and turning, 6-8 walking and
// dashing, 9-13 a jump and its landing, 14 a dash back, 15 the dodge, 16-18 guarding (standing, crouching, in the air),
// 19 and 20 reeling, 21 and 22 reeling from a hit on the guard, 23 down and getting up, 25 caught by a throw, 26 on the rest: 27 the attacks
// with a button, 28 with a direction, 29 out of a dodge, 30 and 31 throws, 32 special moves, 33-35 the gauges' moves
constexpr uint32_t kStepKind = 0x06;
constexpr uint16_t kKindJump = 9, kKindLand = 13, kKindDashBack = 14, kKindDodge = 15, kKindGuard = 16, kKindGuardAir = 18, kKindReels = 19, kKindGuardReels = 21, kKindGuardReelsLow = 22, kKindDown = 23, kKindCaught = 25,
                   kKindAttack = 27;
// What it does (32 bits): this one gets up from the ground, and is free at its end
constexpr uint32_t kStepFlags = 0x10, kStepGetsUp = 0x800000;
// How it stands (16 bits): 0 up, 1 crouching, 3 in the air
constexpr uint32_t kStepStance = 0x08;
constexpr uint16_t kStanceAir = 3;
// How its attack has to be guarded (16 bits): 0 either way, 1 standing, 2 crouching, 3 it cannot be; and how strong the
// attack is (16 bits, 0: none). Known from the move's first frame. (The game's computer player reads the same word to
// choose its guard: 0x8C041238)
constexpr uint32_t kStepGuard = 0x24, kStepStrength = 0x26;
constexpr uint16_t kGuardHigh = 1, kGuardLow = 2, kGuardNone = 3;

// --- the boxes the game tests ---

// Every fighter and thing thrown is drawn from parts, and each part's picture has its own boxes, turned with it: rectangles
// with an angle. 0x8C03D1B8 counts a thing's boxes and 0x8C03D25A works one out (its kind, its middle, half its width and
// height, its angle): VolumesOf in game.cpp is that routine again
// - its picture's parts: a pointer to what is drawn (0 for a thing of one picture, whose own is at kPicture), and one to
//   the parts' places as they are now (at +0x104 a pointer to 40 bytes a part)
constexpr uint32_t kPicture = 0x80, kParts = 0x88, kPose = 0x8C, kPosePlaces = 0x104, kPlaceSize = 40;
constexpr uint32_t kPlaceCell = 0x00, kPlaceTurn = 0x0C, kPlaceAcross = 0x10, kPlaceDown = 0x14;
// - what is drawn: its flips (bit 2 left for right, bit 3 up for down), a model (its parts' count, their lists of
//   pictures, 16 bytes each, how many lists each has), the pictures' table, and which list each part takes (32 bits each)
constexpr uint32_t kDrawnFlips = 0x20, kDrawnModel = 0x34, kDrawnCells = 0x38, kDrawnLists = 0x50;
constexpr uint32_t kFlipAcross = 4, kFlipUp = 8;
constexpr uint32_t kModelParts = 0x10, kModelLists = 0x14, kModelListsEach = 0x20, kModelListSize = 16, kCellsTable = 0x18;
// - a part's picture: how many boxes (16 bits), and from +0x20 28 bytes each: a kind (32 bits), then across and down from
//   the part's place, width and height (floats), an angle (16 bits, 65,536 a turn)
constexpr uint32_t kCellBoxes = 0x1A, kCellFirst = 0x20, kCellBoxSize = 28;
constexpr int kBoxesMost = 96;
// - which kinds of box are there now, in what the fighter plays of its move (a pointer): bit 16 up, the body's (0 and 1
//   there unless their bit is set, 2 to 11 only while it is); the low sixteen bits after it, the attacks' (from 20)
constexpr uint32_t kPlayed = 0x90, kPlayedBody = 0x0C, kPlayedAttack = 0x10;
constexpr int kKindBodyMost = 11, kKindAttackBox = 20;
// - a step's own box for the whole fighter (32 bits: which of its data's, 20 bytes each from the pointer at +0x14; below 0
//   none). One of kind 2 is there in all the others' place
constexpr uint32_t kStepBox = 0x20, kStepBoxMoves = 0x80, kDataBoxes = 0x14, kDataBoxSize = 20;
// - a thing of one picture: its scales (floats), its angle, its flips, and its boxes: a list whose count is at +0x14 and
//   pointers from +0x18, each to five words (kind, across, down, half the width and the height)
constexpr uint32_t kPictureWide = 0x0C, kPictureHigh = 0x10, kPictureTurn = 0x14, kPictureFlips = 0x18, kPictureCells = 0x38;
constexpr uint32_t kStepTurns = 0x14, kStepTurned = 8;
// - the box that keeps the fighters apart (0x8C036FC2): half the width and the height, standing and crouching, in the
//   character's numbers (a pointer in its data at +0x10)
constexpr uint32_t kDataNumbers = 0x10, kPushStanding = 0x20, kPushCrouching = 0x28;
constexpr uint16_t kStanceCrouch = 1;
// - the view's height over the stage (a float beside kMatchView), and where the picture's middle and foot are in it
constexpr uint32_t kMatchViewUp = 0x3C;

// --- the animations (runtime/model.h; games/rumblef/src/model.cpp) ---

// A fighter's motion (32 bits, as 0x8C03CBAE sets it), and its pose's (+0x8C): the parts' count, the motion with its bank
// in the high half (bank 1: the character's own), the frame the parts were last posed at (a float, -1: none), each part's
// keys as last found (68 bytes a part, five of its words at +48 set to -1 with a new motion: 0x8C0160E4) and the motions'
// bank: how many at +0x10 (95 for Zen), and at +0x14 their table, 16 bytes each with the last frame at +8
constexpr uint32_t kMotion = 0x94, kPoseParts = 0x10C, kPoseMotion = 0x110, kPosePosed = 0x118, kPoseCache = 0x11C, kPoseCacheSize = 68,
                   kPoseBank = 0x124, kBankMotions = 0x10, kBankTable = 0x14;
// The character's data (its work's +0x288): how many steps its moves have and where they are, kStepSize bytes each; a
// step's motion is its first halfword (-1: the one before goes on), and how far the frame goes on each frame a float
constexpr uint32_t kDataStepCount = 0x1C, kDataSteps = 0x20, kStepSize = 0x118, kStepSpeed = 0x0C;
// The character select's cursor, 32 bits a side (RAM with one and two presses down: 0, 1, 2)
constexpr uint32_t kCursor = kGame + 0x84;
// Where the viewer keeps player 2, far under the stage (the view follows the higher fighter up, never down)
constexpr float kAway = -3000;

// --- the game's computer player ---

// Each side's work, 36 bytes from here: what it does next (a pointer to a script at +8), its level (a byte: 0 to 7) at
// +0xC. 0x8C040C30 makes it as a round begins, for a fighter with kStateComputer; the fight's every frame asks that
// state who works a fighter (0x8C033C4E), so either may take over at any moment
constexpr uint32_t kComputer = 0x8C3E48C0u, kComputerSize = 36, kComputerScript = 8, kComputerLevel = 0x0C;
constexpr uint32_t kScriptFlags = 4, kScriptAtOnce = 0x08000000;
// The level by the setting (eight of them, eight bytes each) and the match it is at; what a level multiplies (two tables of
// eight floats)
constexpr uint32_t kLevels = 0x8C0A199Cu, kLevelHandicaps[2] = {0x8C0A19F4u, 0x8C0A1A14u};
// A character's scripts: from its work's +0x288 (its data), +0x30, the first
constexpr uint32_t kWorkData = 0x288, kDataScripts = 0x30;

// The buttons (the JVS bits), as the How To Play screen names them, in the order of the cabinet's panel: light punch,
// strong punch and dodge over light kick and strong kick. Each was pressed alone in a match
constexpr uint16_t kLP = 0x0200, kSP = 0x0100, kD = 0x0080, kLK = 0x0040, kSK = 0x0020;
inline constexpr const char *kButtonNames[6] = {"LP", "SP", "D", "LK", "SK", ""};

} // namespace naomicomp::rumblef

namespace naomicomp::model {
struct Description;
}
namespace naomicomp::rumblef {
const model::Description &Viewer(); // the model viewer's facts (model.cpp)
}
