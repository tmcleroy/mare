// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Metal Slug 6's RAM and code, as found (games/mslug6/PROGRESS.md says how)
#pragma once

#include <cstdint>

namespace naomicomp::mslug6 {

// The credits shown (16 bits; copies at +4 and elsewhere): 0, then 1, 2 with coins in, one less for each Start. Found
// from dumps at those counts
constexpr uint32_t kCredits = 0x8C386904u;

// 0 while the game loads (Now Loading, the warning), 1 from the attract show on, 2 in a game. Found from dumps over
// the start: coins dropped while it is 0 are all counted later at once (12 credits)
constexpr uint32_t kRunning = 0x8C3868D3u;

// The developers' switches (32 bits): 0 on every board, cleared as the game starts (0x8C05ADD0), and tested where the
// game decides: 0x80 the soldier can't be hurt (0x8C085BF4, 0x8C096484, 0x8C0A6F12), 0x400 grenades and a vehicle's
// cannon shells not used up (0x8C07D184 and five more), 0x800 a weapon's ammunition not used up (0x8C07DFFA), 0x100000
// the mission's clock stopped (0x8C06BC5E). Found from every test of the word in the program, each bit then set by
// hand and seen to do it
constexpr uint32_t kSwitches = 0x8C386938u;
constexpr uint32_t kSwitchUnhurt = 0x80u, kSwitchGrenades = 0x400u, kSwitchAmmo = 0x800u, kSwitchClock = 0x100000u;

// The warning shown at each start: a loop (0x8C0CF358 its first instruction each pass, reached by a branch) counting
// its frames in the routine's stack word +96 up to 600. Found from the loop's code
constexpr uint32_t kWarningPass = 0x8C0CF358u, kWarningCount = 96;
constexpr uint32_t kWarningEnd = 600;

// The board's game settings as the game holds them while it runs (copied from its saved record, 0x8CE93444, at each
// start; the test menu's GAME SETTINGS): the soldiers a game begins with (a byte, 1 to 99: HERO), whether a game can
// be continued (1 yes), the difficulty (0 to 7: LEVEL 1 to 8, 3 on a new board). Found from the game's reads of them
// (0x8C07A96E the soldiers, as a player's game begins) and dumps
constexpr uint32_t kSetSoldiers = 0x8C2EF834u, kSetContinue = 0x8C2EF835u, kSetDifficulty = 0x8C2EF836u;

// Each player's record (player 2's kPlayerSize on), all 0 until a game (or the attract show's play) begins: +0 the
// player (0, 1), +4 a pointer (0 until then), +0xE the weapon's ammunition (16 bits: 0xFFFF the pistol's none to count,
// 100 with a heavy machine gun picked up), +0x16 the player's state (0 in the game, 3 player 2 not joined), +0x17 the
// soldiers left after the one playing (set from kSetSoldiers as a game begins, one off as each new soldier comes in:
// 0x8C07AA04), +0x1F the grenades (10 at a start).
// The soldier's object holds a pointer to its record at +0xB0. Found from dumps (a grenade thrown: 10, then 9) and the
// code that sets them
constexpr uint32_t kPlayers = 0x8C3D3AF0u, kPlayerSize = 0x100;
constexpr uint32_t kPlayerTable = 4, kPlayerAmmo = 0xE, kPlayerState = 0x16, kPlayerSoldiers = 0x17;
constexpr uint32_t kPlayerGrenades = 0x1F;
constexpr uint8_t kStateIn = 0;

// The mission (a byte, 0 to 4 for Missions 1 to 5; the attract show's plays are 6 and 7) and its part (the byte after),
// both set by 0x8C06B6CC (r4 the mission, the part 0) as a mission begins: a new game calls it with 0 (the call
// returning to 0x8C0694CA), the attract show with its play's number (0x8C05D35E), the end of a mission with the next
// (0x8C06B722).
// Found from the attract show's two plays (the mission byte 6 and 7, 0 in a game) and the routine's callers
constexpr uint32_t kMission = 0x8C3FB93Au, kPart = 0x8C3FB93Bu;
constexpr uint32_t kMissionBegins = 0x8C06B6CCu, kNewGameReturn = 0x8C0694CAu;
constexpr int kMissions = 5;

// The mission's clock (a BCD byte: 60 at a start, down a second at a time; the byte before it the frames)
constexpr uint32_t kClock = 0x8C3FB939u;

} // namespace naomicomp::mslug6
