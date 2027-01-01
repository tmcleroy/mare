// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Dead or Alive 2 Millennium (set doa2m): what is known of its RAM, with how it was found (games/doa2m/PROGRESS.md).
#pragma once

#include <cstdint>

namespace naomicomp::doa2m {

// The credits (32 bits): 0, 1, 2 with no coin, one and two in, 1 again after Start (dumps); held at 7, only this one
// made the title's CREDIT(S) say 7
constexpr uint32_t kCredits = 0x0C3224FC;

// The I/O board's test as the game starts ("TESTING I/O. WAIT SEVERAL MINUTES", about 50 seconds): the frames left (32
// bits, counted down from about 2,400: 1435, 935, 435 at frames 1000, 1500, 2000) and the seconds it shows (a byte)
constexpr uint32_t kIoTestLeft = 0x0C2CD0AC;

// --- where the game is (bytes; RAM dumped through the attract, the mode and character choices, a round, its knock-out
// and replay, and the next round) ---

// The game's step: 0 the attract, 1 the mode and character choices, then from the fight's introduction on the mode's own:
// 2 Story, 3 Time Attack, 5 Survival, 9 Tag Battle, also when the second player is in (each mode chosen and logged, alone and
// with two players)
constexpr uint32_t kStep = 0x0C24252A;
constexpr uint8_t kStepAttract = 0, kStepChoosing = 1, kStepStory = 2, kStepTimeAttack = 3, kStepSurvival = 5, kStepTagFight = 9;
// The choice screen up: 1 the mode select, 2 the character select (0 otherwise)
constexpr uint32_t kSelectScreen = 0x0C25357B;
constexpr uint8_t kModeSelect = 1, kCharacterSelect = 2;
// The round's part: 0 the introduction, 1 fought (the players have their controls: a punch pressed from its first frame
// came out), 2 the knock-out, 3 and 4 its replay
constexpr uint32_t kRoundPart = 0x0C253128;
constexpr uint8_t kRoundIntro = 0, kRoundFought = 1;

// The round's clock: its seconds (99 as a round begins) and the frames of the second (counted down from 60); the time
// a round is given (99) and the frames of a second (60) beside them
constexpr uint32_t kClockSeconds = 0x0C2560F9, kClockFrames = 0x0C2560FA;
constexpr uint8_t kClockFull = 99;

// Who is in (32 bits each, 1 in: player 1's, then player 2's). Player 2 joins at the character select or during a
// fight (a challenger), not at the mode select
constexpr uint32_t kPlayerInOne = 0x0C242608, kPlayerInTwo = 0x0C24260C;
// The character select's choices made (bytes, 1 once made: player 1's, player 2's). A challenger's select has player 1's
// already made; with player 2 in before player 1 has chosen, both choose
constexpr uint32_t kChosenOne = 0x0C242FCD, kChosenTwo = 0x0C24301D;
// 1 while the computer plays player 2's side (a one-player game), 0 once player 2 has joined (16 bits)
constexpr uint32_t kComputerTwo = 0x0C24309E;
// Who each player fights as (32 bits: Kasumi 11, Ayane 13)
constexpr uint32_t kCharacterOne = 0x0C243240, kCharacterTwo = 0x0C24324C;

// --- the fighters ---

// A record for each fighter, 0x68 bytes: player 1's, player 2's (then the partners' in a tag battle). Where it stands
// (floats: across, up, along) and its health (16 bits, 300 full; the bars are drawn from it: held at 300, player 1's
// bar stayed full through Zack's hits). The 16 bits after it hold a hit's damage for a frame, until the game takes it
// off the health: written over, the hit does nothing
constexpr uint32_t kFighters = 0x0C2544F0, kFighterSize = 0x68;
inline constexpr uint32_t Fighter(int n) {
    return kFighters + static_cast<uint32_t>(n) * kFighterSize;
}
constexpr uint32_t kAcross = 0x08, kUp = 0x0C, kAlong = 0x10, kHealth = 0x24;
// Who works it (a byte): 1 its player's controls, 0 the computer (read each frame where its next move is chosen, 0x0C04EA28:
// from the last sixteen changes of its controls, or by the computer's own routines)
constexpr uint32_t kByPad = 0x04;
// The rounds the fighter has won this match (a byte): one more at the knock-out's frame, 0 again a while after the
// match (logged over random versus play, 2026-12-27: player 1's went 1, 2 at its two knock-outs and was cleared some
// 440 frames after the second, once the loser had left)
constexpr uint32_t kRoundsWon = 0x07;
constexpr uint32_t kHealthFull = 300; // (a one-on-one fight's, as the board is first set; a tag battle's is 240)
// What the last hit took off (16 bits)
constexpr uint32_t kLastDamage = 0x2A;

// The game's short names for the buttons, in JVS order: Free (the hold), Punch, Kick
// What each side is doing (bytes, player 1's then player 2's): 0 free, 3 in a move of its own, 7 guarding a hit (its
// guard's stun), 9 hit; and in a move, its phase: 0 starting, 1 its hit out (active), 2 recovering. Seen over a punch
// walked into player 2 and one player 2 guards (a RAM log each frame): player 1 3 from the press's next frame, its phase
// 1 the frame before the hit lands, player 2 9 (or 7 guarded) from the landing for eleven frames
constexpr uint32_t kState = 0x0C25311C, kMovePhase = 0x0C25311E;
constexpr uint8_t kStateFree = 0, kStateMove = 3, kStateGuarded = 7, kStateHit = 9;
constexpr uint8_t kPhaseActive = 1, kPhaseRecovery = 2;
// --- what is tested for a hit ---

// The game's own test, read from its code back from a hit (0x0C082C40; 0x0C082B9C calls it each step for a side whose
// move is out, with nothing touched by it yet): up to 15 balls of the attacker against up to 16 parts of the other, each
// part a ball or a capsule (a ball swept from one place to another: an arm, a leg, the body). Tables for each side, in
// floats: the attack's balls (kAttackKinds: 1 in use; two bytes each) with their places (x, y, z) and radii; the parts
// that can be hit (kPartKinds: 0 none, 1 a ball, 3 a capsule; two bytes each) with the balls' places and radii and the
// capsules' two ends and radii. (A few fighters' tables are read in another order when a side's word at 0x0C2536AE is
// -1; not seen. The places are drawn as the tables have them.)
constexpr uint32_t kAttackKinds = 0x0C25443C, kAttackPlaces = 0x0C253F88, kAttackWides = 0x0C2540F0;
constexpr uint32_t kPartKinds = 0x0C254478, kBallPlaces = 0x0C253898, kBallWides = 0x0C253A18;
constexpr uint32_t kCapsuleEnds = 0x0C253C08, kCapsuleWides = 0x0C253F08;
constexpr uint32_t kAttackCount = 15, kPartCount = 16;
constexpr uint8_t kKindBall = 1, kKindCapsule = 3;
// In a fighter's record (bytes): the part of its move, as kMovePhase but the one the test goes by; what it is doing, as
// kState; and a byte that is 1 for one of the states that cannot be touched
constexpr uint32_t kRecordPhase = 0x3D, kRecordState = 0x37, kRecordGuarded = 0x4F;
// Doing one of these a side is not hit whatever touches it (0x0C0616F8 leaves at once: 12 and 15 always, 10 and 11 while
// kRecordGuarded is 1)
constexpr uint8_t kSafeStates[] = {12, 15}, kSafeWhileGuarded[] = {10, 11};

// --- the camera ---

// The fight's view: a matrix of 16 floats, the world's x, y and z and its move, a row each (what is in front has its z
// below 0); and the pixels of a 640x480 picture for one across or up at one away (749.83: 35.5 degrees up and down. The
// 815.25 and 787.30 at 0x0C2CE004 are not the fight's: boxes made with them stood a tenth too far from the middle)
constexpr uint32_t kCameraView = 0x0C253228, kPictureScale = 0x0C3123DC;

// The operator's settings, as the game keeps them while it runs (read from its save as the board starts; the test
// mode's STORY MODE and VERSUS MODE pages, each changed a step at a time and RAM compared): each the index of the choice
// on its page
constexpr uint32_t kSetCpuDifficulty = 0x0C2563FA; // CPU DIFFICULTY: 0 Beginner, 1 Normal, 2 Hard, 3 Very hard
constexpr uint32_t kSetStoryLife = 0x0C257AD4;     // LIFE: 0 to 4 (shown 1 to 5)
constexpr uint32_t kSetVsMatchPoint = 0x0C256E7D;  // VS MATCH POINT: 0 to 4 (rounds to win, 1 to 5)
constexpr uint32_t kSetVsLifeGauge = 0x0C256E75;   // VS LIFE GAUGE: 0 Smallest .. 4 Largest, 5 No limit
constexpr uint32_t kSetVsSetTime = 0x0C256404;     // VS SET TIME: 0 30 s, 1 40, 2 50, 3 60, 4 No limit

// The mode select's cursor (two bytes, the same): 0 Story, 1 Time Attack, 2 Survival, 3 Tag Battle
constexpr uint32_t kModeCursor = 0x0C2430CC;
constexpr uint8_t kModeTag = 3;
// The buttons (the JVS bits): Free (guard, and holds), Punch, Kick
constexpr uint16_t kFree = 0x0200, kPunch = 0x0100, kKick = 0x0080;
inline constexpr const char *kButtonNames[6] = {"F", "P", "K", "", "", ""};

} // namespace naomicomp::doa2m
