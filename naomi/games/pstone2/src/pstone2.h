// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Power Stone 2 (set pstone2): what is known of its RAM, with how it was found (games/pstone2/PROGRESS.md).
#pragma once

#include <cstdint>

namespace naomicomp::pstone2 {

// The credits (32 bits): the coin library's state (docs/BIOS.md) is at 0C6F1D90, its credits at +0x10 (5 written on
// the title showed CREDIT(S) 5; its display block at 0C6F1E6C, filled by the library's +0x20)
constexpr uint32_t kCredits = 0x0C6F1DA0;

// Who is in and where the game is (bytes; dumps at the title, the player select with one and two players in, the stage
// select, a battle's opening and its fight):
//   kPlayersIn  bit 0 player 1, bit 1 player 2 (0 on the title and in the attract loop)
//   kChoosing   on the player select, the players still choosing (each bit cleared as that player picks); 0 after
//   kInBattle   0 until a battle's stage is set up (the selects), then the players in it (1 or 3)
constexpr uint32_t kPlayersIn = 0x0C29B238;
constexpr uint32_t kChoosing = 0x0C29B239;
constexpr uint32_t kInBattle = 0x0C29B23D;

// (0C29B234, 16 bits, is no battle's clock: a minute's frames for the bookkeeping, 0C024648 counting it down from 3600
// and adding one to the play minutes at 0C3C6398 at 0. A battle has no time limit: 7800 frames of one in a training
// session ran with no end, the stage moving on to its next part by itself)
// The fight is on while a fighter is among what can be hit (kBodiesList below): none from the opening's first shot, all
// four from the frame the players have their controls (two stages, logged from the stage select on). (The byte at
// 0C2F5E82, taken for this once, stayed 0 through a fight on the airship and turned 1 nine seconds into another)

// The four fighters' characters (32 bits each, in slot order; -1 not chosen yet): 0 Falcon, 1 Ryoma, 2 Wang-Tang, 3 Jack,
// 4 Gunrock, 5 Galuda, 6 Ayame, 7 Rouge, 8 Pete, 9 Gourmand, 10 Julia, 11 Accel (the test menu's debug names' order)
constexpr uint32_t kCharacters = 0x0C29B240;

// The fighters: four records of kFighterSize, player 1's first (the players' slots 1 and 2, the computer's 3 and 4)
constexpr int kFighterCount = 4;
constexpr uint32_t kFighters = 0x0C3B5E80;
constexpr uint32_t kFighterSize = 0x3938;
constexpr uint32_t Fighter(int n) {
    return kFighters + kFighterSize * static_cast<uint32_t>(n);
}
constexpr uint32_t kSlot = 0xA0;    // (32 bits) the slot, 1 to 4
constexpr uint32_t kPlace = 0xA4;   // (floats) where it stands: x, height, z
constexpr uint32_t kHealth = 0x1DC; // (float) 1000 full, 0 knocked out; the HUD's bars follow it
// (byte) 1: played by the game's computer, 0: by its player's controls. The one byte of the records alike in the
// computer's four (slots 3 and 4 in two battles, 2 in a one-player one) and unlike in the players' three. Written 0 for
// slots 3 and 4, those two stood still with the slot's label in place of ENEMY; written 1 for slot 2, player 2's
// fighter played itself as ENEMY and went for player 1 (pictures in PROGRESS.md)
constexpr uint32_t kComputer = 0x379C;
// For frame data (2026-12-27), from random play in a training battle with the hit lists logged alongside, then single
// and repeated presses of each button on flat ground. What a fighter is doing (a byte): 7 in an attack, from its first
// frame through its recovery, 0 the frame it can act again (a press then starts the next: kick 48 frames, a punch 28,
// player 2's kick 64), 4 / 5 / 6 a jump's take-off, flight and landing. The state (a byte): 1 standing or moving, 2 or 3
// on the frames its attack is in the hit list. Reeling (a byte): not 0 from a hit that does damage (from the hit's frame
// or up to 5 after it: the hit's freeze) until the fighter can act. The move's number (+0x1B0) runs only from startup
// through the active frames; the damage code (0C068B4C) writes 90 to a hit's timer (+0x38B4, 16 bits) on every hit
// that leaves health, held while the fighter is down, then counted down a frame at a time
constexpr uint32_t kDoing = 0x3791, kMoveState = 0x203, kReeling = 0x91;
constexpr uint8_t kDoingAttack = 7, kMoveStateIdle = 1;
constexpr float kHealthFull = 1000.0f;
// (Health refills: what it is held above until it comes back: more than any one attack seen took)
constexpr float kHealthLeast = 300.0f;
// (the damage readout: hits less than this many frames apart are one combo)
constexpr int kComboGap = 60;

// --- what is tested for a hit ---

// Each step the game puts what can hit and what can be hit in lists, and tests every pair (0x0C05B082; read from its code
// back from a punch's damage at 0x0C068A3E): four parts of the arena, kListRoom entries of three words each (whose it
// is, its volume, 0), the counts after (one per part). A thing over two parts is in both. A fighter's own is its record +
// kFighterThing (a fighter knocked down is out of the list until it is up); its attack is in the list for just the frames it can hit (a punch: from the frame it landed, eleven)
constexpr uint32_t kHitsList = 0x0C37CB20, kHitsCount = 0x0C37F0A0;
constexpr uint32_t kBodiesList = 0x0C37F0B0, kBodiesCount = 0x0C381630;
constexpr uint32_t kListParts = 4, kListRoom = 200, kListEntry = 12;
constexpr uint32_t kFighterThing = 0x7C;
// What may hit it (16 bits, in whose it is; tested against the other's bits at +0x128): 0 nothing
constexpr uint32_t kBodyTouchedBy = 0x12C;
// A volume: its shape (a byte), its middle (floats: x, height, z) and its sizes (floats: 0C05AC08 picks the test by the
// two shapes). A ball: its radius. A box, square to the arena: half its width, height and depth. A cylinder, upright: its
// radius and half its height
constexpr uint32_t kVolumeShape = 0x01, kVolumeMiddle = 0x08, kVolumeSizes = 0x14;
// (a box more than this from its middle to a side is about the whole arena: the airship has one below its deck, 1100 by
// 1300 by 150, always in the list)
constexpr float kArenaWide = 600;
constexpr uint8_t kShapeBall = 0, kShapeBox = 1, kShapeCylinder = 2;

// --- the camera ---

// Player 1's of four alike: how far off the picture is (float, pixels: 640; its size and middle follow, 640x480 about
// 320, 240), then the view: a matrix of 16 floats, the world's x, y and z and its move, a row each (what is in front has
// its z below 0). Found by searching a dump for a matrix that puts the four fighters where the picture has them
constexpr uint32_t kPictureAway = 0x0C3C4B84, kCameraView = 0x0C3C4B98;

// The board's settings, as the game reads them in play: a block the game makes from the cart's settings (0C024B18 copies
// them in from the 16 bytes at 0C3C63F8: the board's own, checked at 0C024A28), with a second copy of some at 0C3C59A0
// (both written). Difficulty 0 to 7 (the test menu's 1 to 8, 4 on a new board), damage 0 to 3 (1 to 4, 2): in a training
// session, the same punches took 155, 207 and 310 off player 2 with damage 0, 1 and 3
constexpr uint32_t kSetDifficulty[2] = {0x0C3C640D, 0x0C3C59CF};
constexpr uint32_t kSetDamage[2] = {0x0C3C640E, 0x0C3C59D0};
// The operator's hidden settings (the game's own CONFIGURATION(2) page, 0C053300 drawing it from these): HIDDEN CHAR 0
// none, 1 Pride, 2 Pride and Mel ("MERU"); kept at 0C3C65EA and copied to 0C3C6412. Both 2 from the title: Pride and Mel
// on the player select
constexpr uint32_t kSetHidden[2] = {0x0C3C65EA, 0x0C3C6412};
constexpr uint8_t kHiddenBoth = 2;

// The board's three buttons: Shot 1 punches, Shot 2 jumps (player 1's height rose to 332 and back), Shot 3 kicks
constexpr uint16_t kJumpButton = 0x0100;
// The dummy's Jumps: frames from one press of it to the next (a jump is over before)
constexpr int kJumpAgain = 60;
inline constexpr const char *kButtonNames[6] = {"P", "J", "K", "B4", "B5", "B6"};

} // namespace naomicomp::pstone2
