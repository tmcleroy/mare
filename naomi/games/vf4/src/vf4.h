// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Virtua Fighter 4 Final Tuned (set vf4tuned, Rev F): what is known of its RAM, with how it was found
// (games/vf4/PROGRESS.md). Several places were first read in mr-finster's Virtua Fighter 4 Recomp (MIT; its
// src/naomi2/vf4_patch.h and docs/play.md), and each was checked here against this port's runs.
#pragma once

#include <cstdint>

namespace naomicomp::vf4 {

// --- the start ---

// A 16-bit word of the program in RAM, as the disc has it and as it is changed to
struct CodeWord {
    uint32_t address;
    uint16_t was, now;
};
// No network wait at boot: the network library's start keeps its "network on" argument (mov r4,r9 at 0x0C07F42A),
// made mov #0,r9 (off); and the network result screen's 1,800-frame wait, a mov.w constant at 0x0C0206AC, made 1.
// Both from mr-finster's vf4_patch.cpp (NETWORK_PATCHES, "BHX"), the words checked in this port's RAM dump at frame 650
constexpr CodeWord kNetworkOff[] = {{0x0C07F42A, 0x6943, 0xE900}, {0x0C0206AC, 0x0708, 0x0001}};

// --- the credits ---

// The credit state the game keeps for the BIOS's coin library (docs/BIOS.md, "Credit state"): player 1's credits (32
// bits, common chute: the only pool). 0, 2, 1 with no coin, two coins, and a Start (dumps); held at 9, Start leaves the
// attract with no coin in (seen). (0x0C370B80 and the display block at 0x0C3E1B90 are copies the game makes of it)
constexpr uint32_t kCredits = 0x0C3E11D4;

// --- where the game is ---

// The game's mode (32 bits: 1 the attract and the title, 2 the character select, 3 a match) and the step in it, 12
// bytes on (32 bits). On the select: 3 choosing, 4 both chosen, 11 leaving it. In a match: 7 the fighters' entrances, 9
// a round's READY, 10 the round fought, 12 to 14 the round's end, 15 the match's. (Logged each frame through a
// two-player start, the select and a round's start: the steps as listed)
constexpr uint32_t kMode = 0x0C24313C, kStep = 0x0C243148;
constexpr uint32_t kModeSelect = 2, kModeMatch = 3;
constexpr uint32_t kStepChoosing = 3, kStepReady = 9, kStepFight = 10;
// (the steps between: the select's 11, its end; then the match's 0 to 6 while it loads, 7 the entrances: logged)
constexpr uint32_t kStepSelectEnds = 11, kStepEntrances = 7;

// Who is at the controls: a byte each player, bit 2 set while a person plays that side (0x14 and 0x16 as players 1
// and 2 joined, 0x08 in the attract; logged)
constexpr uint32_t kHuman = 0x0C370C84;
constexpr uint8_t kHumanBit = 0x04;

// On the character select: a byte each player, 1 once it has chosen (player 1's, then player 2's: each set on the
// frame its choice was pressed, cleared as the select ends; dumps either side of each choice)
constexpr uint32_t kChosen = 0x0C299294;

// Who plays each side, as the match loads: a byte a player, 1 the computer, written by the game in the match's step 2
// from who is in (kHuman) and copied into the fighter's record (+2) as it loads (watched in a game against the
// computer and in a versus one). A side whose kHuman byte is 0x08 (not in: the attract's, and the computer's side's)
// while the match loads is the computer's in its fight: player 2's made so from the select's end in a versus game, the
// computer played it, looking as it should, and hit player 1. Written here as well, the side moved but its fighter
// was drawn wrong (its look, +3 in the record, is worked out from this); either written once the fight is on, the
// side stood still
constexpr uint32_t kComputerSide = 0x0C29F9E0;
constexpr uint8_t kHumanNotIn = 0x08;

// The round's clock: frames left (16 bits; 1,780 some seconds into a round of the board's 30) and a float copy of it
// 0x1C on, which the game counts down and the 16 bits are made from
constexpr uint32_t kClock = 0x0C292558, kClockFloat = kClock + 0x1C;

// The rounds each player has won this match (bytes), then the last round's winner and the match's (0 player 1, 1 player
// 2; 0xFF: none yet). Logged over three versus matches of random play (2026-12-27): the counts go up at a round's end
// (step 12) and are cleared only at step 4 of the next match; the last round's winner is 0xFF while a round is fought;
// the match's winner is never put back to 0xFF (it stayed 1 from the first match on), so it is not read
constexpr uint32_t kRoundsWon = 0x0C2925D0;
// A round's end (its count gone up) and the match's last step, its winner shown (after its last round's 12 to 14)
constexpr uint32_t kStepRoundEnd = 12, kStepMatchEnd = 15;

// The stage the fight's loading reads (32 bits: 16 the dojo in the snow), and each player's fighter (32 bits a
// player) as the select leaves it (14 Goh and 15 Brad, as chosen in the run read)
constexpr uint32_t kStage = 0x0C2926DC, kFighterChosen = 0x0C2926E0;

// --- the fighters ---

// A fighter's record (player 1's, then player 2's); the fight's work pointers (0x0C29F9F0, one a player) point at them
constexpr uint32_t kFighters = 0x0C37BA30, kFighterSize = 0x86C;
inline constexpr uint32_t Fighter(int n) {
    return kFighters + static_cast<uint32_t>(n) * kFighterSize;
}
// Its life (16 bits: 201 full, 10 taken by a punch) and its most
constexpr uint32_t kLife = 0x10, kLifeMost = 0xF8;
// What it is doing (bytes): +5 1 while in a move or reeling from one (0 standing about, walking, guarding), +6 the
// move's phase (0 before it can hit, 1 while it can, 2 after, 3 its last frames). Logged each frame through a punch
// that missed, one that hit and one that was guarded
constexpr uint32_t kInMove = 0x05, kPhase = 0x06;
constexpr uint8_t kPhaseHits = 1;
// Reeling: a count (16 bits) set as a hit or a guarded one lands (17 for a punch that hit, 15 for one guarded),
// counted down to 0 as the player gets its controls back; and a byte, 1 while the hit was taken (0 while guarded)
constexpr uint32_t kReeling = 0x12, kHitTaken = 0x1A;
// Where it stands (floats: x, y up, z), the arena's middle at 0 (a round begins at x -1 and 1)
constexpr uint32_t kPlace = 0xA8;
// The move's id (16 bits, the same through each move: logged through eight) and the kind of hit it is (16 bits, set as
// the move begins, kept until the next): 0x01 the punches that are guarded standing (a standing punch, an elbow, a
// rising one), 0x08 the kicks that are (a standing kick and a middle one), 0x02 a crouching punch and 0x10 the low kicks
// (two: each hit a dummy that guarded standing, and was guarded crouching)
constexpr uint32_t kMoveId = 0x60, kMoveHit = 0x330;
constexpr uint16_t kMoveLow = 0x02 | 0x10;
// The evades' ids (each from a tap of the stick up or down, 2026-12-23, training: every fighter's evade lasts some 33
// frames, the id held through it; a tap of 1 to 8 frames evades, as up held does, again and again, circling). The stick
// still held up or down as an evade ends goes on circling: held down there, the fighter does not crouch until the
// stick is let go (the guard button held as it ends stops that, and down crouches as ever)
constexpr uint16_t kMoveEvadeOut = 0x21, kMoveEvadeIn = 0x23;

// What the game tests for a hit (its code read from the frame's hit back: 0x0C06E600 takes a hit, 0x0C072180 tests for
// one): each fighter is 26 balls about its bones, every one of a fighter's against every one of the other's, each
// moved from where it was the frame before to where it is (so a fast arm cannot step over a head). The fighter's work
// record (pointed at from +0x3C) has where they are now (a pointer to 26 places of three floats; the frame before's
// 4 on) and how wide each is (floats, the radius), and a bit for each ball that attacks in the move being done
// (0x1E0, the four of one arm, in Goh's standing punch). A touch counts while the fighter's flags at +0x20 have
// 0x4000: on for the very frames its phase byte is 1 (logged through a punch and a kick)
constexpr uint32_t kWork = 0x3C, kBallsNow = 0x04, kBallsAttack = 0x18, kBallWide = 0x3F8;
constexpr uint32_t kBallCount = 26;
constexpr uint32_t kAttackFlags = 0x20, kAttackHits = 0x4000;
// A side with either of these is not hit (0x0C06E600 leaves at once: its flags at +0x18 and +0x24)
constexpr uint32_t kBodyFlags = 0x18, kBodyNotHit = 0x00040100, kBodyFlags2 = 0x24, kBodyNotHit2 = 0x08;
// In the flags at +0x18: a person has the side (set as the fight is set up, 0x0C063420, from bit 2 of its kHuman byte). Set
// with that byte in a fight against the computer, the side answers to player 2's controls
constexpr uint32_t kBodyByPerson = 0x04;

// --- the camera ---

// The fight's camera (floats): the eye, the eased eye 12 on, the point looked at 24 on (the eye at z 3.45 in front of
// the two at a round's start: the screen's right is +x)
constexpr uint32_t kCamera = 0x0C370CE0, kCameraLooksAt = 24;
// How wide it sees, up and down (degrees: 45) and the picture's shape (1.333), then its view: a matrix of 16 floats,
// the world's x, y and z and its move, a row each; what is in front has its z below 0 (found by searching a dump for
// a matrix that takes the eye to 0)
constexpr uint32_t kCameraWide = 0x0C370D2C, kCameraShape = 0x0C370D30, kCameraView = 0x0C370D70;

// The game's names for its fighters, by number (14 Goh and 15 Brad as seen; the rest in the game's order, not each
// seen)
inline constexpr const char *kFighterNames[] = {"Akira", "Sarah", "Jacky", "Lau",    "Pai",  "Kage",  "Wolf",   "Jeffry",
                                                 "Lion",  "Shun",  "Aoi",   "Lei-Fei", "Vanessa", "Dural", "Goh", "Brad"};

// The buttons, in JVS order (button 3, held by player 2, put it in its guard: seen)
inline constexpr const char *kButtonNames[3] = {"P", "K", "G"};
constexpr uint16_t kPunch = 0x0200, kKick = 0x0100, kGuard = 0x0080;

// --- the board's settings ---

// The game's record in the battery RAM: at 0x218, its size (32 bits) at 0x1FC and 0x200 (0x32D4), its check (16 bits,
// the NAOMI's CRC with 0x1021 added: computed over a saved record and matched) at 0x1F8 and 0x208, and a second copy
// right after the first. Its first word is the game's mark (0x20040530). The game keeps two copies of it in main RAM
// as it runs (found by searching dumps for the record's bytes), reads its settings from them and writes them back to
// the battery RAM now and then (its counts of games played and the like): each setting poked into either copy took
// effect in the next fight (the time limit and the life both changed), and so did the corner icons'
constexpr uint32_t kRecordInSram = 0x218, kRecordSizeAt = 0x1FC, kRecordSize = 0x32D4;
constexpr uint32_t kRecordCheckAt = 0x1F8, kRecordCheckAt2 = 0x208;
constexpr uint32_t kRecordMark = 0x20040530;
constexpr uint32_t kRecordCopies[2] = {0x0C2943C8, 0x0C3744E8};
// The test menu's GAME ASSIGNMENTS, a byte each from the record's start (each found by changing it and reading the test
// menu; the time limit and the life against the computer seen here too, and a new board's record read): the computer's level 0-4 (very easy to very hard), the life 0-3 (180, 200, 220, 240) in a
// game against the computer and in a versus one, the rounds to win 1-5 in each, the time limit 0-2 (30, 45, 60
// seconds) in each, stage select 0-1 (random, the player's), continue 0-1 (on, off), the versus finish 0-5 (off, or
// the wins that end a versus run)
constexpr uint32_t kEnemyLevel = 0x0B, kLife1P = 0x0A, kLifeVs = 0x09, kRounds1P = 0x06, kRoundsVs = 0x05, kTime1P = 0x08,
                   kTimeVs = 0x07, kStageSelect = 0x0C, kContinue = 0x0E, kVsFinish = 0x0F;
// The operator's switches for the network and the card readers (NETWORK, ADVERTISE CONNECT, CARD 1P and 2P), from the
// record's start: any on shows the card and network icons in the screen's corners; all four 0, none is shown (poked
// in a copy: the icons gone from the next screen on)
constexpr uint32_t kCornerSwitches[4] = {0x1618, 0x1619, 0x162A, 0x16B4};

} // namespace naomicomp::vf4
