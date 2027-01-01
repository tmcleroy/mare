// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Border Down's RAM and code, as found (games/bdrdown/PROGRESS.md says how)
#pragma once

#include <cstdint>

namespace naomicomp::bdrdown {

// The credits shown (32 bits): 0, then 1, 2, 3 with coins in, one less for each Start. Found from dumps at those four
// counts (thirteen words matched); set to 7, only this one made the start screen's CREDIT(S) say 7
constexpr uint32_t kCredits = 0x0C1B2180u;

// The Japan-only warning shown at each start: the top of its task's loop (the task begins at 0x8C09C764), run once a frame
// with the frames left in r14 (600, 0x258, at first; one off at 0x8C09C7AC, and at 0 the warning ends). Found from a word
// that went down one a frame and would reach 0 as the warning ended (the task's r14, kept while it sleeps)
constexpr uint32_t kWarning = 0x8C09C78Eu;

// The stage (32 bits, 0 to 5; put at a choice before a game's stage loads, the game begins there) and the border it is
// played on (0 green, 1 yellow, 2 red; one on at each miss, and a miss on red is the continue screen). The border found
// from dumps over a run that let every ship be hit; the stage beside it. Used by tools/explore.sh's recipe
constexpr uint32_t kStage = 0x0C1C7244u, kBorder = 0x0C1C7248u;

// A game begun (r4 the play's object): called just after the stage, the border and the score to reach are set to a game's
// first and the difficulty (kDifficulty, 16 bits: 0 easy, 1 normal, 2 hard, 3 mania) copied from the board's settings, and
// before the player's record takes them. The attract's demo begins here too. Found by reading back from the writes to a
// player's record (its stage and border, 0x8C09B7FC), and the difficulty by stepping it in the test menu
constexpr uint32_t kNewGame = 0x8C09B79Cu, kDifficulty = 0x0C1C7250u;
constexpr int kStages = 6;

// The ship lost (kShipLost): the border decides, red to the continue screen (at 0x8C09B14C), any other to the BORDER DOWN screen
// (0x8C09B180). After that screen the miss is kept in the player's record (kMiss: r4 the play's object, whose +0xC0 is the
// record; r5 the border the game goes on at), and the stage begins again from the record. The record's border (kRecordBorder, a
// byte) is until then the one the stage was played on. Found with watches on the record and on the play's state over three misses
constexpr uint32_t kShipLost = 0x8C09B142u, kMiss = 0x8C09B984u;
constexpr uint32_t kPlayRecord = 0xC0, kRecordBorder = 0x44;

// The border select left: a stage's start values worked out from the border for stage 1 (kStartValues, called from here with
// kStartValuesFrom to go back to), then for every stage the stage and the border kept in the record (kBorderChosen). The
// screen offers yellow and red only to a player whose score has met the stage's quota, so not at a game's start
constexpr uint32_t kStartValues = 0x8C0814D0u, kStartValuesFrom = 0x8C12D496u, kBorderChosen = 0x8C12D49Cu;

// What the play is at (bits): 1 player 1's game begun, 2 player 2's, 4 a stage's introduction, 0x10 the attract's story,
// 0x20 the attract's demo, 0x40 the play on. Logged through a whole game of three misses and through the attract
constexpr uint32_t kFlags = 0x0C1C7240u;
constexpr uint32_t kGameBegun = 0x3u, kIntroduction = 0x4u, kDemo = 0x20u, kPlayOn = 0x40u;

// The ship (a pointer; 0 with none), and in it (kLaserMeter, a float) the laser: 100 a level, the level shown one more than
// its hundreds, filling as time goes and enemies are shot, a break laser taking half a level or more. Found from the ship's
// words logged beside the HUD's bar
constexpr uint32_t kShip = 0x0C1C7D68u;
constexpr uint32_t kLaserMeter = 0x1210u; // (from the pointer; its level is a byte at +0x1218)

// Whether anything can hit the ship (32 bits, 1 in the program as loaded, nothing writes it): read before the ship is looked
// at for a hit (0x8C08E5CA) and before the walls (0x8C12E064 and three more). At 0 everything passes through
constexpr uint32_t kCanBeHit = 0x0C154870u;

// The hit tests' lists: kColliders points at them, and at +4 is the list the last step tested. A collider: +0 the next, +6
// what it is (16 bits), +8 what it can be hit by, +10 how many circles it is made of, +12 the box around them (left, top,
// right, bottom), and from +28 the circles, kCircleSize each: x, y, radius (floats). All already on the board's picture,
// 640 by 480 from its middle. Found from the ship's box, which follows the stick, and the list it is in
constexpr uint32_t kColliders = 0x0C1C7D18u;
constexpr uint32_t kColliderIs = 6, kColliderHitBy = 8, kColliderCircles = 10, kColliderFirst = 28, kCircleSize = 24;
// (what each bit is, from random play through the six stages: 1 the ship, 2 its shots, 4 and 8 its lasers, 0x10 the enemies, 0x40
// their bullets, 0x80 their lasers; 0x100, 0x400 and 0x800 are few, and hit the ship too)
constexpr uint32_t kIsShip = 0x1u, kIsBullet = 0xC0u;
constexpr float kShownWidth = 640.0f, kShownHeight = 480.0f;

// Scoring. This stage's score (32 bits) and the score its border asks for; the break laser's hits in the stage in all (16
// bits) and in the last break; the boss's time left (32 bits, signed, 60 a second; 0 until a boss's clock starts); and the
// rank (16 bits). The breaks found from dumps around two breaks of 25 and 13 hits, the rest beside them and from the result
// screen's code (0x8C091860), which adds to the stage's score, if it comes to more than nothing, kBreakPoints for each hit
// and the time's points: kTimeMost at 0 seconds left, kTimeEarly less for each second left (none from kTimeFrom on),
// kTimeLate less for each second over. The rank begins at the difficulty's and the border's (kStartValues), climbs with
// time at the stage's and border's rate (0x8C081590) and stops at 65,535; the enemies' code reads it
constexpr uint32_t kStageScore = 0x0C1C7228u, kQuota = 0x0C1C7230u, kRank = 0x0C1C724Cu;
constexpr uint32_t kBreaks = 0x0C1C7254u, kBreak = 0x0C1C7258u, kBossTime = 0x0C1C7268u;
constexpr int kBreakPoints = 5000, kTimeMost = 3000000, kTimeEarly = 60000, kTimeLate = 300000;
constexpr float kTimeFrom = 50.01f;

// The music: CRI's ADX streams from the disc's files, as Under Defeat's (the same library: its routines matched, byte for
// byte but for the addresses). ADXT_StartFname (r4 the stream, r5 the file's name) stops the stream first (ADXT_Stop, r4 the
// stream; from there it returns to kAdxStopInStart); the stream's +8 is its file, whose name is at +64. The game keeps three
// streams (0x0C1C7280): the stages' music and most bosses' on the first (the sound chip's voices 56 and 57), some bosses' on the
// second (58 and 59), and on the third (60) the ship's engines (TAKEOFF, DASH1, DASH2), which are left alone. The voices found
// by logging those playing from the streams' buffers through every stage
constexpr uint32_t kAdxStart = 0x8C065F80u, kAdxStop = 0x8C065524u, kAdxStopInStart = 0x8C065F90u;
constexpr uint64_t kMusicVoices = uint64_t{0xF} << 56;
constexpr uint32_t kStreamFile = 8, kFileName = 64;
// (the program is loaded: ADXT_StartFname's first words)
constexpr uint32_t kLoaded = 0x4F222FE6u;
// The music's files, the songs' numbers in this order (the game's own table's order, 0x8C152E28)
constexpr const char *kMusicFiles[] = {
    "STAGE1.ADX",   "STAGE2.ADX",   "STAGE3G.ADX", "STAGE3Y.ADX", "STAGE3R.ADX", "STAGE4A.ADX",  "STAGE4B.ADX",
    "STAGE4V2.ADX", "STAGE5.ADX",   "STAGE6AB.ADX", "STAGE6CD.ADX", "BOSS_A.ADX", "BOSS_B.ADX",  "BOSS_C1.ADX",
    "BOSS_C.ADX",   "BOSS_D.ADX",   "BOSS_E.ADX",  "BOSS_E2.ADX", "BOSS_F1.ADX", "BOSS_F2.ADX",  "LASTBOSS.ADX",
    "ATRACT.ADX",   "SELECT.ADX",   "NAME.ADX",    "ENDING.ADX",  "END_B.ADX",   "STAFF.ADX"};

} // namespace naomicomp::bdrdown
