// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Cannon Spike: what is known of its RAM (how each was found: games/cspike/PROGRESS.md)
#pragma once

#include <cstdint>

namespace naomicomp::cspike {

// The credits as the game shows and spends them (32 bits)
constexpr uint32_t kCredits = 0x0CBB22F8;

// The mission a game is at (32 bits, 0 the first). A new game puts 0 there as its player select begins, in the delay slot
// of the call that returns to kNewGame (the attract's demos set theirs elsewhere)
constexpr uint32_t kMission = 0x0C9F8000, kNewGame = 0x0C03936E;

// The hidden characters. How many the player select's cursor goes through (5, 6 with Bulleta, 7 with Rockman too) is worked
// out as it begins, from the board's settings (a code in the test menu sets them), just before kSelectBegins is returned
// to; kCammy2Open is the routine that says whether Cammy's second outfit is open
constexpr uint32_t kSelectCount = 0x0CAEB058, kSelectBegins = 0x0C037C96, kCammy2Open = 0x0C045126;
constexpr uint32_t kSelectAll = 7;

// The hit areas: spheres. A list for each group (the players and their shots, the enemies, the rest) and channel (what
// hits, what is hit, bodies): kAreas + 0xC a group + 4 a channel. Each thing in it (+0xC + 4 a channel the next) has the
// model's parts (+4 a channel, the next at the same place in each), each part its spheres (+0xC + 4 a channel, the next at
// +0x14); a sphere's place in the world at +0, its scale +0xC, its record in the ROM +0x10 (the radius at +0xC there), and
// for what hits, more spheres on its way since the last step at +0x18
constexpr uint32_t kAreas = 0x0CAC8644, kAreaGroups = 3;
constexpr uint32_t kAreaHits = 0, kAreaHurt = 1; // (the channels)
// The camera: the world to the eye (16 floats, a place's row times it; the eye looks down -z) and the picture's scale
constexpr uint32_t kView = 0x0CBACAA0, kViewScale = 0x0CBACD7C;
constexpr float kShownWidth = 640.0f, kShownHeight = 480.0f;

// The HUD's block for each player: it holds the player's own count of specials, not a copy of it
constexpr uint32_t kHud = 0x0CACB854, kHudSize = 0x94;
constexpr uint32_t kHudObject = 0x18;   // the player's object in play (0: not in; it moves from scene to scene)
constexpr uint32_t kHudSpecials = 0x40; // the specials in stock (32 bits)

// An object: one of a pool of 0x280 bytes each
constexpr uint32_t kObjectsFrom = 0x0CA10000, kObjectsTo = 0x0CA6B000;
constexpr uint32_t kHealth = 0xC4, kHealthFull = 0xC8; // floats: 0 brings the continue screen; a full bar is 10 as a
                                                       // game begins and longer with a pickup (11 seen)
constexpr float kHealthAtStart = 10.0f, kHealthMost = 40.0f; // (what a full bar can be: any other is no player's)

constexpr uint32_t kSpecialsAtStart = 2;

// The players' buttons on the board (JVS bits). Button 4 marks, as button 3 does; the three together are the special
constexpr uint16_t kShot = 0x0200, kAttack = 0x0100, kMarking = 0x0080, kButton4 = 0x0040;

} // namespace naomicomp::cspike
