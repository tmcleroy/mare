// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Fist of the North Star's RAM, as far as it is known (games/fotns/PROGRESS.md says how each was found)
#pragma once

#include <cstdint>

namespace naomicomp::fotns {

// The coin and credit record (from 0x8C1C1434; its routines at 0x8C11D800-0x8C11F800, Sammy's coin library)
// - its first byte: 1 is free play to the routine at 0x8C11E7A6 (may a player start?), which then answers yes at
//   once, and the title shows "FREE PLAY". But it is not the whole setting: held at 1, the select screen takes no
//   choice (the free play feature drops coins instead). 0 here (the board's settings, in the flash, are erased)
constexpr uint32_t kFreePlay = 0x8C1C1434u;
// - the credits shown (a byte): 0, 1, 2 with each coin, one less at Start
constexpr uint32_t kCredits = 0x8C1C1440u;

// Each side's work area: a pointer each in the table at 0x8C1A8D2C (player 1's, then player 2's; null until the
// fight's set up: the game itself then reads through the null pointers, into the BIOS's space). Found from the hit
// routine (0x8C02597A calls the score routine 0x8C100448 with them in r10) and the health routine below
constexpr uint32_t kWorkTable = 0x8C1A8D2Cu, kWorkSize = 0x2000;
// - health (16 bits): 192 full, 0 down. 0x8C0FFAD4 (side, amount) adds to it, clamped to 0..192; the game calls it with
//   +1 each frame while the health is under the refill limit (+0x9E, 16 bits: lost health above it comes back; it
//   falls more slowly than the health, as the bar's dark part). RAM compared over three hits: 192, 181, 173, 165
constexpr uint32_t kHealth = 0x98, kHealthRefillLimit = 0x9E;
// - held in hit stun (a byte: 1 from a hit until the side is free again; +0x102 and +0x104 the same, +0x108 15 through
//   it). Found from RAM every two frames over two single hits on player 2: 1 for 20 frames from each
constexpr uint32_t kBeingHit = 0x100;
constexpr uint16_t kHealthFull = 192;
// - the side's state (a byte at +0): bits as below. Standing 0x82, crouching 0x84, in the air 0x88; through an attack
//   the "can act" bit is off (Kenshiro's crouching B: 0x04 from its first frame to its last); a hit's stun 0x12; holding
//   back as an attack comes 0xC4 (crouching), the guard bit on from the guard's first frame (the guard is taken as the
//   attack starts, before it can hit) to the last of the guard stun. Found from RAM every frame over a crouching B hit,
//   guarded and whiffed, and when the side first acted: a button pressed each frame from the end of the stun on
constexpr uint32_t kState = 0x00;
// (0x20 alone: lying on the ground after a knock-down, the side's action 93; holding down there keeps it down 16 frames
// longer, 20 in all, however long it is held: the late getting up. Nothing else changes it: no roll. Seen after a forward
// D, each direction and button tried)
constexpr uint8_t kStateDown = 0x20;
constexpr uint8_t kStateStanding = 0x02, kStateCrouching = 0x04, kStateAir = 0x08, kStateHit = 0x10, kStateGuard = 0x40,
                  kStateCanAct = 0x80;
// - in an attack of its own (a byte: 1 from the attack's first frame to its last, recovery included)
constexpr uint32_t kInAttack = 0xF9;
// - the side's attack's guard type (a byte, set from the move's first frame and left as it was after it): 0x10 an
//   overhead (guarded only standing: Kenshiro's 6A hit a crouching guard and was guarded standing), 0x08 a low (guarded
//   only crouching: his 2D and 3D hit a standing guard), 0x80, 0x20 or 0 the rest (guarded either way: standing A and D,
//   4D, 6D, C+D, A+B). A jumping attack has 0xFC. Found by comparing the work area over each move's frames, then
//   each of 16 moves against a dummy guarding crouching and then standing (the contact told by kTicks starting again)
constexpr uint32_t kGuardType = 0x18D;
constexpr uint8_t kGuardOverhead = 0x10, kGuardLow = 0x08;
// - a count of frames (16 bits), one more a frame; it starts again at 0 as an attack connects with the side (hit or
//   guarded), and stands still through the hit's freeze on both sides (13 frames for Kenshiro's crouching B: its move
//   took 30 frames whiffed, 43 connected)
constexpr uint32_t kTicks = 0x130;
// - the Aura gauge (a float at +0xB0, 0 to 256): 0x8C100084 (side, amount) adds to it, clamps it, and has the HUD's
//   bar follow (0x8C0DF6D8, below); 0x8C10006E returns it whole. Found from RAM over a run of hits (the attacker's
//   grew 30.8, 92.4, 154, 184.8, the defender's about half as fast), then the routine that writes it
constexpr uint32_t kAura = 0xB0;
constexpr float kAuraFull = 256;
// - the Boost gauge (16 bits at +0xE2, 0 to 222: three stocks of 74): 0x8C100FDC (side, amount) adds to it at each
//   contact (2 guarded, 4 hit, 8 the attacker), clamps it and has its bar follow (0x8C0DFEC4). Held at 96 in a poke, the
//   BOOST bar showed a stock and a part
constexpr uint32_t kBoost = 0xE2;
constexpr uint16_t kBoostFull = 222;

// The game's computer player (fotns.h's facts on it, PROGRESS.md for how they were found):
// - the match's table of the sides (12 bytes each from the match's +0x218): +1 is 1 for a side the computer plays (both
//   in the attract demo, player 2 against the computer), 0 for a person's. 0x8C015192 (side) reads it
constexpr uint32_t kMatchSides = 0x218, kMatchSideSize = 12, kMatchSideComputer = 1;
// - in the same table, the rounds each side has won (a byte at +4): one more for the round's winner about 175 frames
//   after its KO (as the round's result is shown), one more for both at a double KO. And the rounds each side won in
//   the match just over (a byte at +0xA): 0 through a match, set for both sides the frame the game has decided the
//   match (about 175 frames after its last KO; the same frame +4 goes back to 0 for both, and the rounds-played count,
//   the match's +0x214, too), back to 0 about 470 frames later, a few frames before the next fight's scene. Found from
//   the match record every frame: an arcade run (seed 77: player 1 won rounds 1 and 3, the computer round 2 at the
//   time-out: +4 went 1-0, then 1-1; +0xA 2-1 when round 3 was over), two-player matches (seed 5: +0xA 2-0, seed 9:
//   0-2), and both sides' health (the work areas' +0x98) poked to 0 on one frame: +4 1-1 after one such double KO;
//   after a second in round 2, +4 2-2 and then +0xA 2-2 (a drawn match). Never set at a round that did not end the match
constexpr uint32_t kMatchSideWins = 4, kMatchSideMatchWins = 0xA;
// - the rounds a side has to win (a byte at +0x32, copied from the board's settings as the game starts: 2 here).
//   Held at 1 from frame 100 on (seed 77's arcade run), the match was over at round 1's result (+0xA 1-0, the frame +4
//   would have gone to 1); +0x30 (also 2) held at 1 changed nothing (+4 1-0 and the fight went on to round 2). A KO
//   that ends the match early (HnK's Fatal KO, not seen) might leave +0xA under it, so MatchResult does not compare
constexpr uint32_t kRoundsToWin = 0x32;
// - each side's control mode (32 bits, set by 0x8C012064 (pad, mode)): 0 a person's pad, 1 the computer, 2 the attract
//   demo's recording; 0x8C1048D4 (side, 1) sets 1 when the match's table says the computer plays the side, else 0. Found
//   by copying a training fight's values into a fight against the computer, half at a time, until the computer stopped
//   (this word alone: 1 there, 0 in training, 2 in the demo); set alone in training it is not enough: the computer's
//   set-up runs as the fight starts (0x8C0147A8, for both sides: 0x8C1048D4, 0x8C107F34, 0x8C0E821A, 0x8C103ADC),
//   after the match's table is read
// - the routines that hand a side over, given its fighter record: 0x8C107F34 to the computer (the character's own
//   computer set-up, from a table of ten at 0x8C154318 by the record's +4), 0x8C107F7C back to a person. The attract
//   demo does it for both sides (0x8C0147D6 on): 0x8C1048D4 (side, 1), 0x8C107F34 (record), 0x8C0E821A (record, 1),
//   0x8C103ADC (record). 0x8C101354 (side) is asked each frame of a fight (whether the side is a person's, for the
//   HUD's bars: the work area's +0x95)
// - (each pad's record is 0xB98 bytes from 0x8C19BD80, its control mode the first word: player 2's at 0x8C19C918)
constexpr uint32_t kControlMode = 0x8C19BD80u, kPadRecord = 0xB98, kControlComputer = 1;
constexpr uint32_t kSetControl = 0x8C1048D4u, kGiveToComputer = 0x8C107F34u, kGiveToPerson = 0x8C107F7Cu;
constexpr uint32_t kComputerStart = 0x8C0E821Au, kComputerReady = 0x8C103ADCu, kIsPerson = 0x8C101354u;

// Each side's character object (the record's +0xCC): its boxes, as this frame has them. +0x0C how many (a 32-bit count),
// then from +0x10 an entry each, 0x18 bytes: a pointer (to the box's definition), its kind (32 bits: 0 an attack box,
// 1 a body box), then left, top, right and bottom (floats, in the stage's units, as the position). Found from the
// object every frame over Kenshiro's crouching B whiffed: 4 body boxes standing; 1 through the startup; an attack box
// low in front and 2 body boxes on its four active frames; 1 through the recovery
constexpr uint32_t kBoxCount = 0x0C, kBoxes = 0x10, kBoxSize = 0x18, kBoxKind = 4, kBoxEdges = 8;
constexpr uint32_t kBoxAttack = 0, kBoxBody = 1;
// - a third kind, 3, on a projectile beside its attack box and the same size (Mamiya's Bow Gun arrow): drawn yellow
constexpr uint32_t kBoxProjectile = 3;
// The collision pool: a pointer at 0x8C19EFC0 (followed by its name, "COLLISION", and 0x30) to 48 entries of 0x490
// bytes, the character objects among them and the projectiles' (the same layout: box count, boxes; the count 0
// when the entry is not in use). Kenshiro against Raoh: Kenshiro's the first entry, Raoh's the second; against
// Mamiya: Kenshiro's the first, Mamiya's the fourth, her Bow Gun's arrow the fifth (an attack box, a kind-3 box and a
// body box, moving 15 units a frame at Kenshiro). Found by scanning the entries every frame, then the pointer to the
// first in RAM
constexpr uint32_t kCollisionPool = 0x8C19EFC0u, kCollisionPoolSize = 48, kObjectSize = 0x490;
// - the first entry's kind: 0 while the side's attack can hit (its attack box out: four frames of Kenshiro's crouching B
//   whiffed, from its eleventh; and through the freeze when it connects), 1 the rest of the time
constexpr uint32_t kAttackIdle = kBoxes + kBoxKind;

// The HUD's gauge bars: an entry of 16 bytes a side, the Aura's from 0x8C1A8CD8, the Boost's from 0x8C1A8CF8. The game's
// routines that move a bar (0x8C0DF6D8 and 0x8C0DFEC4, called with the side, the value before and after) write the
// value before (16 bits, +0), after (+2), before again (+4), then 1 (+6: moving), 1024 (+8), -64 (+10), 1 (+12); the bar
// then slides from one to the other. Found as the writer of the bars' values (NAOMICOMP_WATCH) over hits
constexpr uint32_t kAuraBar = 0x8C1A8CD8u, kBoostBar = 0x8C1A8CF8u, kBarStride = 0x10;
constexpr int16_t kBarMoving = 1, kBarStep = 1024, kBarSpeed = -64;

// The camera: the picture's left and top edges in the stage's units (floats), drawn one to one to the 640 x 480
// picture (on Stage 1 the ground, y 984, is 440 pixels down). Found as the floats that moved with the background's
// as player 1 walked player 2 back; a fighter's x less the left edge is where the picture shows it
constexpr uint32_t kCameraLeft = 0x8C19E9ACu, kCameraTop = 0x8C19E9B0u;
// - the camera's left edge again at 0x8C19E9B4 and 0x8C19E9C4 (all three the same each frame), and the point it
//   centres on, the fighters' middle (0x8C19EA0C): 479.9 with them at 159.8 and 800, the left 161.9 (it follows a
//   little behind). The left stays within 0 and the stage's width less 640
constexpr uint32_t kCameraTarget = 0x8C19EA0Cu;
// - the bounds the fighters are held within, left at 0x8C19E9DC and right 8 bytes on (320 and 960 as a round begins;
//   109.8 and 854 with player 1 walked back to the left of the view): 0x8C021440 on keeps each fighter's x inside them.
//   Found as the routine that wrote player 1's x back from where Start over had put it (a write watch)
constexpr uint32_t kFighterBounds = 0x8C19E9DCu;
constexpr uint32_t kCameraLefts[] = {kCameraLeft, 0x8C19E9B4u, 0x8C19E9C4u};
// The stage, in the fighters' units: 1280 wide (Stage 1 and the fountain: the camera's left at most 640), a fighter
// about 50 from its end (Raoh walked back to 1226 by Kenshiro, who was 94 behind; Kenshiro walked to 50, Mamiya to
// 1233: the game puts one placed past it back); a round starts with them at 480 and 800
constexpr float kStageWidth = 1280, kWall = 54, kCornerApart = 94;
constexpr float kPictureWidth = 640, kPictureHeight = 480;

// The match's state: its address at 0x8C13BCC0 (0x8C01422C returns it)
// - the score, 32 bits a side from +0x1EC (700 a hit landed: the routine at 0x8C100448 adds to it)
// - the round's clock in frames (32 bits at +0x248), one less a frame; the screen shows it in seconds (a copy at
//   0x8C1A8D24). Found from three dumps a second apart
// - the difficulty (a byte at +0x28): 0 Beginner, 1 Easy, 2 Normal, 3 Hard, 4 Maniac, as the test menu's Game settings
//   name them (copied from the board's settings as a game begins; the menu's own copy at 0x8C1A8894 and another at
//   0x8C1A830C play no part in a fight). Found as the byte 4 in a fight against the computer after Maniac was saved in
//   the test menu, 2 at Normal; set from the select screen on, the computer's play changes (from the fight's start)
constexpr uint32_t kMatch = 0x8C13BCC0u;
constexpr uint32_t kDifficulty = 0x28;
constexpr uint32_t kScore = 0x1EC, kClock = 0x248;
constexpr uint32_t kClockFull = 99 * 60;

// Each side's fighter record: *(*(kFighters) + 0x40 + 4 * side) (0x8C1525B4 holds the fight's structure; the hit
// routine has it in r7). 0xEC bytes; found as r12 and r14 of the hit routine (attacker and defender)
constexpr uint32_t kFighters = 0x8C1525B4u, kFighterTable = 0x40;
// - the position: x a float at +0x2C (pixels: 476.75 and 610.75 as a round begins on Stage 1; walking right then left
//   moved player 1's by +4 against the other side and -110), a copy at +0x34
constexpr uint32_t kPosX = 0x2C, kPosXCopy = 0x34;
// - y a float at +0x30 (984 standing on Stage 1, smaller higher up: 797 at the top of a jump), a copy at +0x38
constexpr uint32_t kPosY = 0x30;
// - the way the side faces (a byte): 1 right, 0xFF left. Both swapped when player 1 jumped over player 2
constexpr uint32_t kFacing = 0x52;
// - the side's character object: a pointer at +0xCC (0x490 bytes; its hit box lists as floats)
constexpr uint32_t kObject = 0xCC;

// Each player's entry (0x50 bytes from 0x8C1A81A8, player 1's then player 2's): +0 the side, +4 1 once the player is
// in (the Start handler, 0x8C083214, sets it as the credit is spent; 0 or 2 before, the player may join then)
constexpr uint32_t kPlayers = 0x8C1A81A8u, kPlayerStride = 0x50, kPlayerIn = 4;

// The select screen's clock: a count in thirtieths of a second (one off every two frames), 600 as the screen opens (TIME
// '20"00), at +0x124 in the record *(0x8C14FE5C) points to (null before the first select screen). Found as the value
// that fell steadily on a session's select screen (487 at 16"20); held, the clock shown stood still
constexpr uint32_t kSelectRecord = 0x8C14FE5Cu, kSelectClock = 0x124;
constexpr uint32_t kSelectClockFull = 600;

// The game's scene (a byte): 1 the title and attract loop, 2 the select screen (from its transition until it fades),
// 7, 8 or 9 the fight (its introduction included; the arcade's stages 1-3 had 7, stages 4 and 5 8; a two-player fight,
// a training session's among them, 9: RAM dumps and traces in each). And the step within it (a byte): 2 while the
// players are choosing on the select screen (3 from player 2's first move of its cursor once player 1 has chosen, 4
// once its list has scrolled: a session's routing stopped at each), 0 once both have; in a fight 2 as a round fades in, 3 and 4 through its
// introductions, 5 while it is fought (to the KO), 0 and 1 the results screen and the black between fights (an
// arcade run traced every frame). Found as the bytes the same on every select screen's dump and different on the
// title's and the fights'
constexpr uint32_t kScene = 0x8C1A8EDAu, kSceneStep = 0x8C1C2E81u;
// Each player's choice made on the select screen (a byte, player 2's 0x24 on): 0 while choosing, 1 from the frame the
// game takes the choosing button. Found from dumps before and after each player's choice (it was 0 before, 1 after,
// and stayed so until the screen ended); player 2's character is in the same records (0x8C19F6E0)
constexpr uint32_t kChosen = 0x8C19F658u, kChosenStride = 0x24;
// A two-player fight (a training session's) is on player 2's character's stage when player 2's choice is made with a
// button (Raoh the statue, Toki the waterfall, Mamiya the fountain; the select clock running out with player 2's cursor
// on Raoh gave the ruined city): there is no Stage row, as in Guilty Gear XX. No byte that sets the stage was found
// (0x8C1A8E8D, which held a different value in each of three fights, is a counter on the select screen)
constexpr uint8_t kSceneTitle = 1, kSceneSelect = 2, kSceneFight = 7, kSceneFightToo = 8, kSceneVersus = 9, kStepChoosing = 2;
// A fight that player 2 came into as a challenger (Start pressed through player 1's game against the computer: the
// HUD's CHALLENGER on both sides) is scene 10, not 9 (seed 11 of a two-player random run: 9 through player 1's first
// fight, 10 from the challenger's fight on; shots at both). Only the online sets' match result (game.cpp MatchResult)
// takes it so far
constexpr uint8_t kSceneChallenge = 10;
constexpr bool IsFight(uint8_t scene) {
    return scene == kSceneFight || scene == kSceneFightToo || scene == kSceneVersus;
}
// 1 through a fight, its introductions too (from before THE TIME OF RETRIBUTION in a training session), 0 on the other
// screens. Not the first frame of control: that is the first the round's clock goes down (game.cpp RoundFought)
constexpr uint32_t kFighting = 0x8C1FCADCu;

// --- the model viewer (model.cpp says how these were found) ---

// The character select's cursors: in the select's record (kSelectRecord), player 1's then player 2's, 32 bits each,
// the characters by their order in the list (Kenshiro 0). Found as the words that counted presses down
constexpr uint32_t kSelectCursor = 0xF8;
// A fighter record's animation player, and a part of the record that is always 0
constexpr uint32_t kAnimator = 0xC4, kRecordNothing = 0x80;
// - the player's: the picture command's data, the animation's number, the frame, the frames left, the flags
constexpr uint32_t kAnimatorData = 0x08, kAnimatorNumber = 0x0C, kAnimatorFrame = 0x0E, kAnimatorLeft = 0x1E, kAnimatorFlags = 0x24;
constexpr uint32_t kAnimatorRuns = 0x02, kAnimatorStepped = 0x04000000;
// The fight's files: a pointer to records of 60 bytes (0x8C017890 finds one by character and side: u16 at +0, low bit
// of +8), a fighter's with its pictures (TEXH), images (ANMH), load lists ("HOSI") and animation bank at
constexpr uint32_t kBanks = 0x8C19EC54u, kBankRecord = 60, kBankOf = 0x34, kBankCount = 0x10, kBankFirst = 0x40;
constexpr uint32_t kAnimationCount = 0x20, kAnimationFirst = 0x24;
constexpr uint16_t kCommandPicture = 50;
constexpr uint32_t kCharacter = 0x04, kSide = 0x0C;  // (in the fighter's record)
constexpr uint32_t kFileSlots = 16, kFilesSide = 0x08, kFilesPictures = 0x14, kFilesImages = 0x24, kFilesLists = 0x28;
// Pictures: their count, flags and from +0x20 one each (an offset, or with flag 0x8000 a pointer) to its header, whose
// +0x10 is its place in video memory (none: decompressed as drawn)
constexpr uint32_t kPictureCount = 0x0C, kPictureFlags = 0x0A, kPicturePointers = 0x8000, kPictureFirst = 0x20, kPictureVideo = 0x10,
                   kNoVideo = 0xFFFFFFFFu;
// Images: a 20-byte entry a group from +0x10 (+4 count, +16 offsets); an image is a head and chunks (u16 type, u16
// length), type 2 a picture (u16 its number), ended by type 1 or 0xFFFF
constexpr uint32_t kImageGroups = 0x0C, kImageFirst = 0x10, kImageGroup = 20, kImageCount = 0x04, kImageTable = 0x10, kChunkPicture = 2;
// Load lists: u16 count at +0x0E, from +0x10 a pointer an animation (0: none) to u16 count and picture numbers
constexpr uint32_t kListCount = 0x0E, kListFirst = 0x10;
// A change asked for with a load: this flag, the animation at +0x10 and the frame at +0x12 (the fighter's update,
// 0x8C0EA05A, then calls 0x8C033310 in place of the step)
constexpr uint32_t kAnimatorLoad = 0x10, kAnimatorLoadFrame = 0x12, kAnimatorLoadAsked = 0x10000000;
// What fights throw off (capes, beams, dust, sparks) and the stage's own things are records of the fighters' kind, 128 of
// 236 bytes from the one the fight's structure points to: what it is at +0x04 (the fighters' two: the character), its own
// number at +0x10 and flags at +0x24 (0x04 or 0x08: over). The game ends one (0x8C0E8A78) with a flag and its address on
// the structure's list of those to take away
constexpr uint32_t kObjectRecord = 236, kObjects = 128, kObjectKind = 0x04, kObjectNumber = 0x10, kObjectFlags = 0x24, kObjectEnds = 0x04,
                   kObjectOver = 0x0C;
constexpr uint32_t kObjectAge = 0x5C; // (16 bits, frames)
constexpr uint16_t kLoadedKinds = 20000; // (from here a special's portrait and the like, with pictures of their own to load)
constexpr int kLoadFrames = 30;
constexpr uint16_t kFightersKinds = 500, kFightersKindsEnd = 1000; // (dust and beams: 528 to 610 seen; the stages' 10, 11, 1000 on)
constexpr uint32_t kEndingCount = 0xDC, kEndingList = 0xE0;
// The picture behind the fight: *(this) + 0x3C is what a special put in the stage's place (0 the stage, 1 blue, 3 and 4
// red, 5 dark). kStageBack (no arguments) takes all of it away again; kObjectsRun, which takes the ended away, is called once a frame
constexpr uint32_t kBehind = 0x8C15268Cu, kBehindWhich = 0x3C, kStageBack = 0x8C0EB26Cu, kObjectsRun = 0x8C0E8AB0u;
// What is attached to a record (a dust or beam maker, a tint) is chained from its +0x6C; kDropAttached (the record) ends all
constexpr uint32_t kDropAttached = 0x8C0CFA0Eu;
constexpr uint32_t kScale = 0x90, kScaleSize = 0x10; // (a record's, a float at +0x94 seen: 0.2 left Juda small)
// (under the ground, where player 2 is held)
constexpr float kAway = 20000, kApart = 200;
constexpr int kPrimeFrames = 6; // (on top of a frame a picture before the first one, before a load is asked again)

} // namespace naomicomp::fotns

namespace naomicomp::model {
struct Description;
}

namespace naomicomp::fotns {

// The model viewer's facts (model.cpp)
const model::Description &Viewer();

} // namespace naomicomp::fotns
