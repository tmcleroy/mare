// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Ikaruga's RAM and code, as found (games/ikaruga/PROGRESS.md says how)
#pragma once

#include <cstdint>

namespace naomicomp::ikaruga {

// The credits shown (32 bits): 0, 2 with two coins in, 1 once Start had taken one
constexpr uint32_t kCredits = 0x0C13BDE8u;

// The players' table: each player's release gauge (a byte, player 2's one on: 10 for each of its 12 boxes, 120 full),
// then each one's ships in stock (player 1's at +2, player 2's at +3: 2 at a start, one off each death; a death at 0
// ends the player's game). Found from dumps over a run that held fire through chapter 1 (the gauge 0, 34, 72, 87, 107,
// 120 as the boxes filled) and over deaths (2, 1, 0)
constexpr uint32_t kPlayers = 0x0C1E7D24u;
constexpr uint32_t kGauge = kPlayers + 0, kStock = kPlayers + 2;
constexpr uint8_t kGaugeFull = 120, kStockStart = 2;

// Each player's record, a pointer to it (32 bits, player 2's four bytes on). The record moves at a chapter's start.
// Its byte +2 is the player's number, +3 its state: 1 coming in, 2 playing, 3 hit (the explosion; after 60 frames a ship
// comes off the stock), 0 for a frame between, 4 not in the game. Bit 0x08 of its first byte, or of its second, keeps
// it from being hit: the playing state's test (0x8C087CD2) skips the hit when either has it. The second's is the
// game's own blinking after a new ship comes in, cleared by a timer (+24); the first's is left alone by the game while
// a player plays. Found with a watch on the state byte (2 to 3 at 0x8C087D82, the ship hit)
constexpr uint32_t kRecords = 0x0C1E7E88u;
constexpr uint32_t kRecordNumber = 2, kRecordState = 3;
constexpr uint8_t kStateComing = 1, kStatePlaying = 2, kStateHit = 3;
constexpr uint8_t kUnhittable = 0x08;

// Each player's chain (player 2's as noted): kChainStatus the kills of the chain's three so far and their colour
// (0x11-0x13 white, 0x21-0x23 black; player 2's the next byte), kChain the chains made one after another (16 bits,
// player 2's two bytes on; 0 when broken), kChains the chapter's chains in all, kMaxChain the most in a row (both 16
// bits, player 2's two on). Found by logging the table through play with the shot held: the status counted 1, 2, 3 as
// enemies of one colour went, the chain one more at each third
constexpr uint32_t kChainStatus = kPlayers + 0x0A;
constexpr uint32_t kChain = kPlayers + 0x3A, kChains = kPlayers + 0x5E, kMaxChain = kPlayers + 0x62;
// The routine each kill counts in (r4 the player, r5 the colour, 1 or 2): with three of the status's colour done, or
// none, a new three begins; one more of its colour counts (the third a chain); one of the other colour puts the chain
// back to 0 (0x8C082D2C) and begins three of its own. Found with a watch on the chain
constexpr uint32_t kChainKill = 0x8C082CA0u;

// The ship's place in its record (floats: x across, -25 to 25; y up the picture, -35.5 at the bottom)
constexpr uint32_t kRecordX = 0x60, kRecordY = 0x64;

// The hits: five lists of bodies (heads at kBodies, 8 bytes each), filled each frame and tested in pairs by
// 0x8C08AB66 (0x8C08A8EC each pair): the ship's shots (2) against the enemies (3), the ships' absorbing fields (1)
// against the bullets (4), the bullets and the enemies against the ships' cores (0). A ship that can't be hit puts
// no core in. A body (28 bytes, the next at +24): +0 its target (+2 its colour, 1 white or 2 black, in the low two bits;
// +8 what it has left to lose, 16 bits), +4 it hits (a byte), +5 it can be hit, +8 the sphere it hits with (or +12's
// when 0), +16 the sphere it is hit in (or +20's). A sphere: x, y, z, radius (floats). Two spheres touch when they are
// nearer than their radii together (0x8C055338)
constexpr uint32_t kBodies = 0x0C1E7EA8u;
enum BodyList { kCores, kFields, kShots, kEnemies, kBullets };

// Where the play is shown: a point x, y at 240 + 8.33x, 320 - 8.33y on the picture stood up (480 by 640). Fitted to
// the ship at its limits (±25, -35.5) and checked with every body's circle over shots of chapter 1
constexpr float kShownScale = 480.0f / 57.6f, kShownWidth = 480.0f, kShownHeight = 640.0f;

// The scene: a scene's tasks set the next scene's number (kNextScene; the mode select's 6 at 0x8C0D14A0, a chapter's
// end the number its start left at kNextChapter), the dispatcher (kSceneStart, called each frame) starts that scene's
// routine from a table by it (0x8C0791CC: 6 to 10 are chapters 1 to 5, 0x8C094B78, 0x8C0A1824, 0x8C0AC6A0,
// 0x8C0B8084, 0x8C0C25A4), and the scene loop (0x8C078F0A) makes it the scene (kScene) and puts 0 in the next. 1 boot,
// 2 the attract loop, 5 the mode select. Found with watches on the bytes and breaks on the table's cases
constexpr uint32_t kScene = 0x0C174E24u, kNextScene = 0x0C174E28u;
constexpr uint32_t kSceneStart = 0x8C0791A8u;
constexpr uint32_t kNextChapter = kPlayers + 20;
constexpr uint8_t kSceneModeSelect = 5, kSceneChapterOne = 6;
constexpr uint8_t kSceneBoot = 1;
constexpr int kChapters = 5;

// The chapters' scripts: words run by an interpreter (0x8C08337C, a task's script place at its +4), each op's routine
// from a table (0x8C0E0010) by the op's number, a routine giving the words to step on or 0 to hold there this frame.
// Op 0x0D (a distance and a routine) holds until the chapter's distance (a float at kDistance, set going at the
// chapter's start, advancing with the scroll and stopped while a boss is fought) passes its own (x 0.0001), then runs
// the routine; 0x13 sets a word so; 0x08 runs a routine; 0x01 starts a script of its own; op 2 (kScriptHold) counts
// one more boss in (kBossesIn) and op 3 holds until none is left. The op 2 before each chapter's boss (its WARNING),
// as logged through each chapter with the ship out of harm: chapter 1 at 7,900 frames in (its mid-boss's op 2 at
// 0x8C0E1030 before it), 2 at 12,400, 3 at 12,800, 4 at 10,800, 5 at 4,200 (its first boss; the last comes after it with no op 2)
constexpr uint32_t kDistance = kPlayers + 0x40, kBossesIn = kPlayers + 0x26;
constexpr uint32_t kScriptHold = 0x8C082E7Cu;
constexpr uint32_t kBossHolds[] = {0x8C0E12ACu, 0x8C0E7DCCu, 0x8C0EE68Cu, 0x8C0F412Cu, 0x8C0F77BCu};

// The sound driver's commands (the game's own driver, on the ARM): sent by a transfer (kSoundSend, r4 a descriptor:
// +8 the commands' address, +12 their length) into the driver's block in sound memory, 16 bytes each: the first word
// the op (low byte), 0xFF, the slot and the kind (top byte); the second the sound's number. Slot 0 plays the music (a
// stop, then a play of the song: 7 the title, 2 from the mode select on through chapter 1, 4, 6, 0x0B and 8 chapters 2
// to 5, each as it starts; 3 the boss of chapters 1, 3 and 4, 5 chapter 2's, 9 chapter 5's); slot 1 the jingles and
// the chapters' voices, the rest the effects. The music plays on the sound chip's voices 0 to 43, the effects on 44 to 63 (logged over the title, which
// has only music, and chapter 1: the shots' samples at 0x1164DC on voices 44 to 46, the music's below 0x100000).
// Found with a log of the game's writes to sound memory (a block at 0x012200 each time a sound changed), then the code
// that writes it
constexpr uint32_t kSoundSend = 0x8C02AF68u, kSendFrom = 8, kSendLength = 12;
constexpr uint8_t kMusicSlot = 0, kSoundPlay = 1, kSoundStop = 2;
constexpr uint64_t kMusicVoices = (uint64_t{1} << 44) - 1;

// The board's game settings (GAME ASSIGNMENTS in the game's test menu), as the game holds them while it runs, read from
// the board's memory at the start: +2 the player stock (1 to 9: ships in all, one of them in play), +3 the difficulty (0
// easy, 1 normal, 2 hard, 3 user select), +4 the extend (0 none, 1 to 3 types 1 to 3). Found in the test program's
// RAM by stepping each setting (0x0C0BA9A0 there), and the same bytes in the game's; holding them at 5 and hard started
// a game with 4 in stock
constexpr uint32_t kSettings = 0x0C1E4054u;
constexpr uint32_t kSetStock = kSettings + 2, kSetDifficulty = kSettings + 3, kSetExtend = kSettings + 4;

} // namespace naomicomp::ikaruga
