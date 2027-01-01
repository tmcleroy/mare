// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Trizeal's RAM and code, as found (games/trizeal/PROGRESS.md says how)
#pragma once

#include <cstdint>

namespace naomicomp::trizeal {

// The credits (32 bits, the BIOS library's own count, which the game's other words follow): 0, then 1, 2, 3 with coins in. Found from
// dumps at those four counts, then by writing each of the 14 words that matched: the others follow this one
constexpr uint32_t kCredits = 0x0C368F84u;

// The players' records: the ships in stock (-1: not in the game), the bombs, the weapon in use (1 to 3)
constexpr uint32_t kPlayers = 0x0C200768u, kPlayerSize = 0x54;
constexpr uint32_t kStock = 0x04, kBombs = 0x40, kWeapon = 0x50;
constexpr int32_t kStockStart = 2, kBombsStart = 2;

// The stage (0 the first; 18 the title)
constexpr uint32_t kStage = 0x0C17C4F0u;
// The scenes: kGoTo begins the one at r4, a routine of its own for each stage. The title's jump to a new game and the attract
// show's are both to stage 1's; the attract show's comes back to kAttractBack. The stages' are from the table of the developers' stage select, left in the game (its words STAGE_1, STAGE_2, STAGE_2_1 and so on: STAGE_2 is
// the unused one, STAGE_2_1 what stage 1 goes on to)
constexpr uint32_t kGoTo = 0x8C06A056u, kAttractBack = 0x8C085ABAu;
constexpr uint32_t kStageScenes[] = {0x8C09F450u, 0x8C0A7E90u, 0x8C0B1794u, 0x8C0BC988u, 0x8C0C9E64u, 0x8C0CF864u, 0x8C092B70u};
constexpr uint32_t kLogosScene = 0x8C0D21A8u, kTitleScene = 0x8C0D60D4u;
// The notice before them writes its first line with the routine at kWriteLine, coming back to kNoticeLineBack, r13 its record: +4
// counts its frames, and past kNoticeEnd it goes on
constexpr uint32_t kWriteLine = 0x8C066ED4u, kNoticeLineBack = 0x8C0D0710u, kNoticeCount = 4, kNoticeEnd = 300;

// The board's settings, 32 bits each, read as they stand: the difficulty (0 to 4), the ships besides the one in play (0 to 4) and
// whether a game that is over can be continued (0 it can). Found by stepping each in the test menu
constexpr uint32_t kSetDifficulty = 0x0C30CF04u, kSetShips = 0x0C30CF28u, kSetNoContinue = 0x0C30CF38u;
// (the first extend's points: 0 until the game has read its settings)
constexpr uint32_t kSettingsRead = 0x0C30CF44u;

// --- the hit tests ---

// Everything that flies is a record in one pool (0x348 bytes each); the ones that can hit a ship are listed by their numbers
// (32 bits each, up to 254, -1 the end), made anew each frame. A record: +0 it is there, +4 its kind (bits), +0x3C its radius,
// +0x44 its spheres when it has several (how many, then for each a radius and a place), +0x74 it was hit, +0x290 where it is
// (x, y, z), +0x2C0 where that is in the board's 640 x 480 picture (x, y), +0x320 (a ship's) the frames nothing hits it yet
constexpr uint32_t kPool = 0x0C17CD4Cu, kThingSize = 0x348;
constexpr uint32_t kDangers = 0x0C3328B4u;
constexpr int kDangersMost = 254;
constexpr uint32_t kThere = 0x00, kKind = 0x04, kRadius = 0x3C, kSpheres = 0x44, kPlace = 0x290, kShown = 0x2C0;
// The ships' records, by the player (pointers; 0 or a record that is not there without a ship)
constexpr uint32_t kShips = 0x0C20014Cu;
// The test (r4 the ship's record): a ship is a point. Against a thing of several spheres or of one, in the game's world; against a
// bullet, in the picture, within kBulletScale times its radius. Its r0: 1 hit. Called from the ship's step, for kShipTested
constexpr uint32_t kHitTest = 0x8C06C766u, kShipTested = 0x8C074D44u;
constexpr uint32_t kIsSpheres = 0x01800002u, kIsBullet = 0x01000010u, kIsSphere = 0x01000002u;
constexpr float kBulletScale = 4.0f;
// (the picture's columns to one of the world's, where the ships fly: from things' places and where each is shown)
constexpr float kWorldScale = 4.0f;
// (the display's registers, by word: the frame buffer a render is drawn into (FB_W_SOF1), and the one shown (FB_R_SOF1); and how
// many renders after a frame's last its step's things are drawn: seen on bullets)
constexpr uint32_t kDrawnBuffer = 0x060 / 4, kShownBuffer = 0x050 / 4;
constexpr uint32_t kDrawnBy = 1;

// --- the music ---

// CRI's ADX streams from the disc's files, as Psyvariar 2's (the same library, its routines told by the text of their errors). A
// song is started by the routine at kAdxStart (r4 the stream, r5 the file's name), which stops the stream first (kAdxStop, r4 the
// stream; from there it returns to kAdxStopInStart); the stream's +8 is its file, whose name is at +64
constexpr uint32_t kAdxStart = 0x8C02E6F8u, kAdxStop = 0x8C02DC9Cu, kAdxStopInStart = 0x8C02E708u;
constexpr uint32_t kStreamFile = 8, kFileName = 64;
// (the voices: the only ones that loop, in the attract show, the select and play; buffers at 0x1FBFC0 and 0x1F7F80 in sound memory)
constexpr uint64_t kMusicVoices = uint64_t{3} << 56;
// The music's files as the game's own table of songs has them (its numbers), at 0x8C101A44, 20 bytes each
constexpr const char *kMusicFiles[] = {"STAGE1.ADX", "STAGE2.ADX", "STAGE3.ADX", "STAGE4.ADX", "STAGE5.ADX", "STAGE6.ADX", "STAGE12.ADX", "CLEAR.ADX",
                                       "BOSS.ADX",   "L_BOSS.ADX", "S_DEMO.ADX", "ENDING.ADX", "NAME.ADX",   "OVER.ADX",   "RESULT.ADX",  "DEMO.ADX"};
constexpr int kFirstBossSong = 8, kLastBossSong = 9;

} // namespace naomicomp::trizeal
