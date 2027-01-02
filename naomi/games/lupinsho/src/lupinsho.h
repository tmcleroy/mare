// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Lupin the Third: The Shooting's RAM and code, as found (games/lupinsho/PROGRESS.md says how)
#pragma once

#include <cstdint>

namespace naomicomp::lupinsho {

// The credits (32 bits): found from dumps with 0, 1 and 2 coins in and after Start (three words matched); set to 5, only
// this one put the title on with CREDIT(S) 5
constexpr uint32_t kCredits = 0x0CB69FF8u;

// Each player's values, a float each, player 2's after player 1's (4 bytes on): the hearts left (found from dumps of a game
// played with nothing pressed: 3, 2, 1 as the picture shows them), the bullets in the gun (one fewer a shot, back to the
// most at a reload) and the most it holds (Lupin's seven, Jigen's six)
constexpr uint32_t kHearts = 0x0CA4C8B0u, kBullets = 0x0CA4C830u, kMagazine = 0x0CA4C840u;

// The guns' adjustment as the game keeps it from the board's settings (GUN ADJUSTMENT in its test menu), six bytes a player:
// what the gun's channels read (their top byte) at the picture's left, right, top and bottom, and at its middle across
// and down. The routines at 0x0C036F40 (across) and 0x0C036F80 (down) make the picture's place of a reading, a
// straight line from the middle to each side. Found by the same bytes in the settings the game writes to a new board's
// memory as it starts (0D E4 0C EE 7A 7C, 14 F0 08 E8 82 76) and by where shots landed
constexpr uint32_t kGunAdjust = 0x0CB67DC4u, kGunAdjustSize = 6;

// The board's settings as the game keeps them, just before the guns' adjustment: GAME DIFFICULTY (+0, 1 to 8, the boxes its
// test menu's page fills) and LIFE (+3, 3 to 8 hearts). 04 04 03 03 on a new board; with the page put to 7 boxes and 5
// hearts, 07 04 03 05 (in the test menu's own copy: it is another program, loaded over the game's)
constexpr uint32_t kDifficulty = 0x0CB67DBCu, kLife = kDifficulty + 3;

// What the game is showing (a float, one of its script's variables): 3 the attract show (its films, the title, the ranking), 5
// its demonstrations of play, 1 the title with a credit in and as a game is joined, 2 a game, 0 the warning and the logos
// as the board starts. Logged over the attract and the start of a game
constexpr uint32_t kShowing = 0x0CA4C36Cu;
constexpr float kAttract = 3, kTitle = 1, kGame = 2;

// The frames its script still waits (32 bits, one fewer each frame): found as the word that counted down through the
// warning (600) and each logo (210)
constexpr uint32_t kScriptWait = 0x0CA4F40Cu;

// The first instructions of the routine at 0x0C036F40, there while the game's own program is in RAM (its test menu and the
// system's menu are others, with other things at these addresses)
constexpr uint32_t kCode = 0x0C036F40u, kCodeThere = 0x4F222FE6u;

} // namespace naomicomp::lupinsho
