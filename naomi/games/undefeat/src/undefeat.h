// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Under Defeat's RAM and code, as found (games/undefeat/PROGRESS.md says how)
#pragma once

#include <cstdint>

namespace naomicomp::undefeat {

// The credits shown (32 bits): 0, then 1, 2, 3 with coins in, one less for each Start. Found from dumps at those four
// counts (twelve words matched); set to 7, only this one made the attract's CREDIT(S) say 7
constexpr uint32_t kCredits = 0x0C12C4E0u;

// The Japan-only warning shown at each start: a task whose routine (kWarning, r4 the task) counts its frames in the
// task's 16-bit word +4 and ends the warning at 600 (0x258). Found with a watch on the count (a word that went up one a
// frame from the warning's start: put at 512, the warning ended there)
constexpr uint32_t kWarning = 0x8C097798u, kWarningCount = 4;
constexpr uint16_t kWarningEnd = 0x258;

// The players: each one's ship (a pointer, player 2's four bytes on), and each one's record (kRecords, player 2's
// kRecordSize on): +0x0C the score (32 bits), +0x11 the ships (3 at a start: the one played and two in stock, one off
// as a ship is hit; at 0 the game is over), +0x12 the bombs (3 at a start and after each ship lost). Found from dumps
// over a run that held fire (the score as shown, the stock icons, a bomb pressed) and a watch on the ships (taken off
// at 0x8C081BB2, in the ship's hit)
constexpr uint32_t kShips = 0x0C16624Cu;
constexpr uint32_t kRecords = 0x0C1658E4u, kRecordSize = 0x14;
constexpr uint32_t kRecordScore = 0x0C, kRecordStock = 0x11, kRecordBombs = 0x12;
constexpr uint8_t kStockStart = 3, kBombsStart = 3;

// The ship (its update 0x8C0818D4, r4 the ship, each frame): +0x3C0 its player's record, +0x3C4 its body (the
// player's object: +0x14 its place, x y z floats; +0xDC set by the collisions when something hits it), +0x41E its
// state (0 between, 1 coming in, 2 playing, 3 hit: the explosion, the stock one less). In the playing state the hit
// word, when set, is cleared and the ship is hit (0x8C081B80). Found with a watch on the state (3 written at
// 0x8C081D1A) and reading back to the test
constexpr uint32_t kShipRecord = 0x3C0, kShipState = 0x41E;
constexpr uint8_t kStateComing = 1, kStatePlaying = 2, kStateHit = 3;

// The board's game settings (GAME ASSIGNMENTS in the game's test menu), as the game holds them while it runs: +0 the
// difficulty (0 easy, 1 normal, 2 hard), +1 the player stock (3 to 5: ships in all). Two copies, both read (the start
// screen's LEVEL and a game's stock follow either), each after the settings' stamp 0x20050919. Found in the test
// program's RAM by stepping each setting (0x0C0BDE84 there), then the same bytes with the stamp in the game's; held at
// hard and 5, the start screen said LEVEL HARD and a game began with four in stock
constexpr uint32_t kSettings[] = {0x0C0F77DCu, 0x0C166620u};
constexpr uint32_t kSettingsStamp = 0x20050919u;
constexpr uint32_t kSetDifficulty = 0, kSetStock = 1;

// The music: CRI's ADX streams from the disc's files, not songs of the sound driver (the same ARM program as Ikaruga's,
// whose commands here only feed the streams). The game starts a stream with ADXT_StartFname (kAdxStart: r4 the
// stream, r5 the file's name), which stops it first (ADXT_Stop, kAdxStop: r4 the stream); the stream's +8 is its file,
// whose name is at +64. The music's stream plays on the sound chip's voices 60 and 61 (its buffers at 0x1FBFC0 and
// 0x1F7F80 in sound memory), the voices' (VOICE_xx.ADX, the radio talk) on 62 and 63, the effects below. Found from the
// file names in RAM (a table at 0x8C0EEF40), a watch on the stream's copy of the name (the copy at 0x8C06672E), breaks
// on its callers, and the voices playing from the stream's buffers, logged through stage 1
constexpr uint32_t kAdxStart = 0x8C05E7C4u, kAdxStop = 0x8C05DD68u;
constexpr uint32_t kStreamFile = 8, kFileName = 64;
constexpr uint64_t kMusicVoices = (uint64_t{1} << 60) | (uint64_t{1} << 61);
// The music's files, the songs' numbers in this order (the game's own table's order, VOICE_xx.ADX left out)
constexpr const char *kMusicFiles[] = {"SELECT.ADX",  "CLEAR.ADX",   "GAMEOVER.ADX", "S1_BGM.ADX",  "S2_BGM.ADX",
                                       "S3_BGM.ADX",  "S4_BGM.ADX",  "S5_BGM.ADX",   "S5_BGMLP.ADX", "S1_BOSS.ADX",
                                       "S2_BOSS.ADX", "S3_BOSS.ADX", "S4_BOSS.ADX",  "S5_BOSS.ADX",  "ENDING.ADX"};

// The scene (a byte): 0 the logos, 1 game over, 2 the story, 5 the start screen and the screens before a game (the
// tutorial, the control setting), 10 a game being played (a game begun at stage 4 goes
// on to 13, one at stage 5 is at 12: 11 and 14 not seen), 15 the attract show's play
constexpr uint32_t kScene = 0x0C154DC5u;
constexpr uint8_t kSceneStart = 5, kScenePlaying = 10, kSceneAttract = 15;
// The stage being played (a byte, 0 to 4), set by the board once as it starts and by the game as a stage is cleared;
// set before a game begins, the game begins there
constexpr uint32_t kStage = 0x0C1658D4u;
constexpr int kStages = 5;

// The hit tests' lists (kColliders: 16 lists, each the first of a chain): a list's colliders are what its bit is
// (+4 the bits it is, +8 the bits it tests against, +12 its shape, +16 the next, +52 the shape's kind: 0 a point, 1 a
// sphere, 2 spheres in a box). A shape's +0 its centre (x, y, z floats), and a sphere's +4 its radius; spheres in a box
// have +0 their list (8 bytes each: the centre, the radius) and +4 their count
constexpr uint32_t kColliders = 0x0C165C68u;
constexpr uint32_t kColliderNext = 16, kColliderShape = 12, kColliderKind = 52;
// (the lists: 0 the ships' cores, 1 and 3 their shots (at things in the air, on the ground), 9 the enemies in the air,
// which hit the ships, 10 those on the ground, 11 the enemies' bullets)
enum ColliderList { kCores = 0, kShotsAir = 1, kShotsGround = 3, kEnemiesAir = 9, kEnemiesGround = 10, kBullets = 11 };
constexpr uint32_t kHitsShip = 0x800u; // (a core's test bits: what can hit it)
// (kind 3: a solid of flat sides, such as a tank's: +0 its sides, kSideSize each (the outward direction, then a corner at
// kSideCorner), +4 their count, +8 the box it is in (kSolidBox: the least and the most x, then y, then z). Kind 4: several
// colliders, +0 pointers to them, +4 their count. Found from the dispatcher's routines, 0x8C071F04 a point against a solid
// and 0x8C07251C a sphere against several)
constexpr uint32_t kSideSize = 24, kSideCorner = 12, kSolidBox = 8;

// A step of the game (0x8C06F5C0) tests the hits (kCollisions, all the lists), and just after (kCollisionsDone) looks at each
// player's body (kBodies, player 2's kBodySize on): one whose hit word (+0xDC, the body's collider's) is set starts the hit
// stop, a byte of 30 (0x0C1658E2) counted down by a step each, with no hits tested and nothing moving. The ship's update
// (0x8C081B80) finds the word after that. The lists are filled again by the step, after the tests
constexpr uint32_t kCollisions = 0x8C070378u, kCollisionsDone = 0x8C06F5FAu;
constexpr uint32_t kBodies = 0x0C16590Cu, kBodySize = 0x118, kBodyHit = 0xDC;

// The camera (16 floats, a column's four after another): a place's x, y, z to the view's, the third row its depth. The
// one after it (+0x40) is the same turned for the board's picture, which the drawing uses. The projection (kProjection,
// four floats: across, down, and the middle, 320 and 240), as the game's drawing has it: 853.3 times x / depth and y / depth
// from the picture's middle (read where 0x8C04E9EE draws a model's points)
constexpr uint32_t kCamera = 0x0C165784u, kProjection = 0x0C10ECF0u;
constexpr float kShownWidth = 480.0f, kShownHeight = 640.0f; // (the picture stood up)
// The display's registers (by word): the frame buffer a render is drawn into (FB_W_SOF1), and the one shown (FB_R_SOF1)
constexpr uint32_t kDrawnBuffer = 0x060 / 4, kShownBuffer = 0x050 / 4;

} // namespace naomicomp::undefeat
