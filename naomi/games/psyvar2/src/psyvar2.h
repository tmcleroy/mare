// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Psyvariar 2's RAM and code, as found (games/psyvar2/PROGRESS.md says how)
#pragma once

#include <cstdint>

namespace naomicomp::psyvar2 {

// The credits (32 bits, the BIOS library's own count, which the game copies each frame): 0, then 1, 2, 3 with coins in, one less
// for each Start. Found from dumps at those four counts (23 words matched): written once, only this one stayed and was read by the
// game. (Not 0x0C2716A6, which shows the same numbers: that is the coin counter in the I/O board's reply, written anew by each
// poll and by Newest controls)
constexpr uint32_t kCredits = 0x0C3D9614u;

// The board's settings (GAME TEST MODE in its test menu), 32 bits each after the stamp "PSY2" and two words: the difficulty (0 very
// easy to 4 very hard), the ships (3 to 5, the one in play counted), the bombs (3 to 5), the screen's way round and whether a game
// can be continued. The game copies them into its own object once, as it starts (kGame + kGameContinue and on: the ships less the
// one in play), and begins each game from those. Found by stepping each in the test menu, then a watch on the game's copies
constexpr uint32_t kSettingsStampAt = 0x0C3F162Cu, kSettingsStamp = 0x32595350u;
constexpr uint32_t kSetDifficulty = 0x0C3F1638u, kSetShips = 0x0C3F163Cu, kSetBombs = 0x0C3F1640u, kSetContinue = 0x0C3F1648u;
constexpr uint32_t kGameContinue = 0x68, kGameDifficulty = 0x6C, kGameShips = 0x70, kGameBombs = 0x74;

// The game (one object): +0x94 the area, +0x98 its letter (0 to 2: A easy, B normal, C hard), +0xA8 the game is over, +0xAC
// nothing can hit the ship (the game's own: read by kPlayerHit). The area and the letter from a log of the object over a run
// through the areas, and from the table of their names (0x0C1B19DC, read with the letter)
constexpr uint32_t kGame = 0x0C29EE94u;
constexpr uint32_t kGameScene = 0x48, kGameArea = 0x94, kGameLetter = 0x98, kGameOver = 0xA8, kGameUnhittable = 0xAC;

// The player (one object; the game is for one at a time): +0xC0 what it is doing (below), +0xC4 the score (32 bits, as shown),
// +0xCC the ships in stock (one less as a ship is hit; below 0 the game is over), +0xD0 the bombs (3 at a start and after each
// ship lost), +0xD4 the neutrino gauge, +0xDC the level (1 at a start),
// +0x140 its place on the picture stood up (x y, floats, from its middle, y downwards). Found from dumps at scores
// read off the screen, and a log of the object over a run to the game over
constexpr uint32_t kPlayer = 0x0C2AA4A4u;
constexpr uint32_t kState = 0xC0, kScore = 0xC4, kStock = 0xCC, kBombs = 0xD0, kLevel = 0xDC;
// The roll: +0x3AC 1 while the machine rolls (2 on its last frame, else 0), +0x3B0 its frames so far (10 in all). It begins as the
// stick, flicked one way and the other, goes back the first way. Found from logs of the player with and without a flick
constexpr uint32_t kRolling = 0x3AC;
constexpr int kFlick = 2; // (frames each way: enough)
enum State : uint32_t { kOut, kStarting, kLeaving, kComing, kOpening, kPlaying, kLevelUp, kHit };
constexpr uint32_t kStockStart = 2, kBombsStart = 3;

// The player told something happened to it (r4 the player, r5 what: 7 hit): the one place that puts it in kHit, if it is
// playing, its gauge is not full and the game lets it be hit. Found with a watch on the state as a ship was lost
constexpr uint32_t kPlayerHit = 0x8C09078Cu, kHitSaid = 7;

// --- the screens ---

// The game told to go to a screen (r4 the game, r5 the screen, r6 what it is told: for an area, which): kSceneArea from the
// character's choice (the call returns to kFromSelect), with the area put at 0 just before. Found by reading back from the
// writes to the area
constexpr uint32_t kGoTo = 0x8C083C40u, kFromSelect = 0x8C0B918Cu, kSceneArea = 6;
constexpr int kAreas = 7;
constexpr int kLastWithCourses = 3; // (areas 1 to 3: the others' two levels are 1,024 and 4,096, past any machine's)
// An area begins (r4 the game): the letter is picked here by the machine's level, from two levels in the area's own numbers, and at
// kAreaBegun (r13 the game) it is picked. Found by watching the letter as an area began
constexpr uint32_t kAreaBegins = 0x8C087374u, kAreaBegun = 0x8C08745Cu;

// The Japan-only notice shown at each start: the top of its wait's step (r13 the notice), which counts its frames in the notice's
// +0x11C and ends it at 600. And the makers' logos after it: the top of their step (r11 the logos), whose way out (kLogosOut, where
// a button pressed goes, with +0x4C put at 1) leads to the title with credits in, else to the story. Found with a watch on the
// fades both end in
constexpr uint32_t kNotice = 0x8C15B530u, kNoticeCount = 0x11C;
constexpr uint32_t kNoticeEnd = 600;
constexpr uint32_t kLogos = 0x8C178F96u, kLogosOut = 0x8C17906Au, kLogosPassed = 0x4C;

// --- the hit tests ---

// A step's hit tests begin here; they go over seven lists (kColliderList bytes each: +4 the first, +12 how many): the machine,
// its shots (two lists), the enemies (two), and what else can hit the machine, bullets among them (two). A collider: +12 the next,
// +20 where it is (a pointer to three floats, x y z), +28 its radius, +36 (a byte) it is gone, +40 it was buzzed. The machine
// (kIsMachine) is hit when its middle is within the other's radius and buzzes when the two circles touch (0x8C095E78); a thing
// farther in is tested smaller, by kDepth / (kDepth + z). Found from the return address of what the player is told when hit
constexpr uint32_t kHitTests = 0x8C095A8Cu;
constexpr uint32_t kColliders = 0x0C3C6CFCu, kColliderListSize = 16, kListFirst = 4, kListCount = 12;
constexpr uint32_t kColliderNext = 12, kColliderPlace = 20, kColliderRadius = 28, kColliderGone = 36;
enum ColliderList : uint32_t { kIsMachine, kIsShot, kIsRoll, kIsEnemy, kIsEnemyToo, kIsBullet, kIsBulletToo };
constexpr float kDepth = 512.0f;
// (the picture stood up, and the display's registers, by word: the frame buffer a render is drawn into (FB_W_SOF1), and the one
// shown (FB_R_SOF1))
constexpr float kShownWidth = 480.0f, kShownHeight = 640.0f;
constexpr uint32_t kDrawnBuffer = 0x060 / 4, kShownBuffer = 0x050 / 4;

// --- the music ---

// CRI's ADX streams from the disc's files, as Border Down's (the same library, its routines told by the text of their errors).
// The game starts a song with the routine at kAdxStart (r4 the stream, r5 the file's name; called from 0x8C08F7C0, never by
// ADXT_StartFname, which is in the program too), which stops the stream first (ADXT_Stop, r4 the stream; from there it
// returns to kAdxStopInStart); the stream's +8 is its file, whose name is at +64. All its music is on the sound chip's voices 56
// and 57 (buffers at 0x1FBFC0 and 0x1F7F80 in sound memory): the only voices that loop, logged from the select to a boss
constexpr uint64_t kMusicVoices = uint64_t{3} << 56;
constexpr uint32_t kAdxStart = 0x8C041AC4u, kAdxStop = 0x8C041068u, kAdxStopInStart = 0x8C041AD4u;
constexpr uint32_t kStreamFile = 8, kFileName = 64;
// The music's files, the songs' numbers in this order (no folder and in capitals: as the disc has them)
constexpr const char *kMusicFiles[] = {"OPNING.ADX",  "SELECT.ADX", "STAGE1.ADX", "STAGE2.ADX",   "STAGE3.ADX",  "STAGE4.ADX",
                                       "STAGE5.ADX",  "ST1BOSS.ADX", "BOSS01.ADX", "BOSS02.ADX",  "LASTBOSS.ADX", "CLEAR.ADX",
                                       "GAMEOVER.ADX", "NAME.ADX",   "ENDING.ADX", "STAFF.ADX"};
constexpr int kFirstBossSong = 7, kLastBossSong = 10; // (ST1BOSS.ADX to LASTBOSS.ADX)

} // namespace naomicomp::psyvar2
