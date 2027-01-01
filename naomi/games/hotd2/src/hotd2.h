// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The House of the Dead 2's RAM and code, as found (games/hotd2/PROGRESS.md says how)
#pragma once

#include <cstdint>

namespace naomicomp::hotd2 {

// The credits (32 bits): found from dumps with 0, 1 and 2 coins in and after Start (six words matched); held at 5, only
// this one made the attract say CREDIT(S) 5
constexpr uint32_t kCredits = 0x0C9D4510u;

// Each player's record (0x100 bytes from 0x0C3D0420, player 2's after player 1's: the code indexes it by the player
// shifted left 8, at 0x0C097324 and 0x0C081E0C) and its lives (a 32-bit word at +0x10; the torches by the 1P): found from
// dumps of a game played with nothing pressed (3 through the story and the first zombies, 0 at the continue screen;
// held at 3, no continue screen)
constexpr uint32_t kPlayers = 0x0C3D0420u, kPlayerSize = 0x100;
constexpr uint32_t kLives = kPlayers + 0x10;
// ... and the bullets in the gun (+0x24, a 32-bit word: 6 when loaded, one fewer a shot; seen 6 for both players as player
// 2 joined, 4 after two shots)
constexpr uint32_t kBullets = kPlayers + 0x24;

// The board's settings as the game keeps them (the copy of the board's memory it reads; its test menu's GAME ASSIGNMENTS
// page compares its own working copy, 0x0C9BF5F0.., with these and writes them back: 0x0C0A5A90): GAME DIFFICULTY (+4,
// 0 VERY EASY to 4 VERY HARD), LIFE SETTING (+6, 0 to 11: the initial and the most lives, 1/3 2/3 3/3 1/4 2/4 3/4
// 4/4 1/5 2/5 3/5 4/5 5/5, from the page's tables at 0x0C111228 and 0x0C111240), BLOOD COLOR (+7: 0 red, 1 green,
// 2 none). Its first two bytes are "bU" once it is read from the board (from frame ~900 of the attract: 62 55 00 00 02 01
// 09 01 01 00 on a new board: Normal, 3 lives at most 5, green)
constexpr uint32_t kBoardSettings = 0x0C3D1098u;
constexpr uint16_t kBoardSettingsMark = 0x5562;
constexpr uint32_t kDifficulty = kBoardSettings + 4, kLifeSetting = kBoardSettings + 6, kBloodColour = kBoardSettings + 7;

// What the game is showing (32 bits: 9 the story's opening, 3 the title, 1 the warning, 8 how to play, 0 as a game is
// set up; found from attract dumps, 9 to frame 3900, 3 at 4100-4300, 1 at 4550, 8 at 4800-5100) and the next it is asked
// to show (-1 none): the game's sequencer (0x0C089060) takes the asked one at the start of a frame, setting the step
// within it (0x0C3D07B8) to 0
constexpr uint32_t kShowing = 0x0C3D07B4u, kAsked = 0x0C40374Cu;
constexpr uint32_t kOpening = 9, kTitle = 3;

// The test menu's memory tests (bytes, words, longs: each returns 0 for good, or the address that failed). They write
// patterns over every word of the RAM, their own code's included, and put each back: the board runs them from the
// cache, so their own code read back meanwhile is as it was; here it would be the patterns
constexpr uint32_t kMemoryTests[3] = {0x0C0891F0u, 0x0C089248u, 0x0C0892B4u};

// Where the wait after the I/O board's second reset begins (mov.l r14,@(40,r15): the count, 1,000,000, in r14), reached by
// the return from sending the reset (0x0C0BE95C)
constexpr uint32_t kResetWait = 0x0C0BE960u;

} // namespace naomicomp::hotd2
