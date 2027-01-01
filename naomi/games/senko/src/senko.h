// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Senko no Ronde: what is known of the game's RAM (each found from dumps and writes of its own runs; games/senko/PROGRESS.md)
#pragma once

#include <cstdint>

namespace naomicomp::senko {

// The credits shown (32 bits)
constexpr uint32_t kCredits = 0x0C1BC6C4u;

// The song playing: a pointer to its entry (its file's name, its loudness) in the game's list of them; 0 before the first
constexpr uint32_t kSong = 0x0C1D6DC8u, kSongs = 0x8C160DD0u, kSongSize = 8;
constexpr uint32_t kSongSelect = 0x8C160E78u; // SELTEST2.ADX: the select screens'

// Its starting: R4 the song's number in the list, R5 the channel (0 the music, 1 a voice); and a channel's stopping (R4)
constexpr uint32_t kSongStart = 0x8C0B6DECu, kSongStop = 0x8C0B6EA8u;
constexpr uint32_t kSongsCount = 26; // (the voices come after)
// (the sound chip's voices the music's two channels play on, whatever the song)
constexpr uint64_t kMusicVoices = uint64_t{3} << 56;

// The choosing: the first player's and the second's bytes, 1 until character and cartridge are both chosen, and the
// time left in 60ths of a second
constexpr uint32_t kStillChoosing = 0x0DC43CB2u;
constexpr uint32_t kSelectTime = 0x0DC43C70u;
constexpr uint32_t kSelectTimeKept = 59 * 60; // (of 60 seconds)

// The match
constexpr uint32_t kStep = 0x0C1CBF7Du;      // (a byte) 0 at the select screens, kStepMatch from the match's loading on
constexpr uint8_t kStepMatch = 2;
constexpr uint32_t kGame = 0x0C1D1D94u;      // bits: who is in, on the player's side of the controls
constexpr uint32_t kOneIn = 0x10, kTwoIn = 0x20;
constexpr uint32_t kHeld = 0x0C1CBFA0u;      // 0 while a round is fought, 4 before START and after it is decided
constexpr uint32_t kSeconds = 0x0C1CBFE0u;   // the clock as shown,
constexpr uint32_t kClock = 0x0C1CBFE4u;     // and in its own steps, 70 a second
constexpr uint32_t kClockFull = 0x0C1CBFD0u; // (what a round starts with)
constexpr uint32_t kClockSecond = 70;
constexpr uint32_t kRound = 0x0C1D7588u;     // rounds decided
// A stage's loading: its number in R4. In a match between two players it is the home of the character of the side that
// did not come in first; kStages: each character's, in the roster's order
constexpr uint32_t kLoadStage = 0x8C0A69F0u;
constexpr uint32_t kLoadStageBack = 0x8C075CF4u;
constexpr uint8_t kStages[] = {2, 0, 7, 1, 4, 5, 3, 6};
constexpr const char *kStageNames[] = {"Changpo's", "Mika's", "Cuilan's", "Fabian's", "Lili's", "Sakurako's", "Ernula's", "Karel's"};

// Each side's part of the match, kSideSize apart
constexpr uint32_t kSideSize = 0xCD8u;
constexpr uint32_t kBossForms = 0x0C1D7608u; // the boss forms left (the loser of a round gets one more)
constexpr uint32_t kWins = 0x0C1D75F4u; // rounds won

// Each side's Rounder: a pointer to it (0: none)
constexpr uint32_t kRounders = 0x0C1D7598u;
constexpr uint32_t kPosX = 0x9Cu, kPosY = 0xA0u; // floats: the middle of the arena is 0
constexpr uint32_t kDoing = 0xACu;               // bits: what it is doing
constexpr uint32_t kNotYet = 0x3u;               // (both sides: the match just loaded, before START holds them)
constexpr uint32_t kReels = 0x20800u;            // (hit: stopped by the hit, then reeling)
constexpr uint32_t kHealth = 0xB4u;              // full at 10,000; at 0 it is in "Vanish"
constexpr uint32_t kBossHealth = 0xB8u;          // the boss form's own (0 outside one)
constexpr uint32_t kGauge = 0xBCu;               // full (MAX) at 3,600
constexpr int32_t kHealthFull = 10000, kGaugeFull = 3600;

// What plays a Rounder: an object of its own. The computer's is wrapped around a player's (kInner; the player's is told so by
// bits of its own kInner), made by a constructor each character has two of, one a class (R4 its memory, R5 the
// Rounder, R6 the player's), and its class's table says how it is let go (R4 the object, R5 1: its memory given back)
// (the pad it is played with, a pointer: each side's own in a two-player match, one nobody holds for the computer's)
constexpr uint32_t kPad = 0x98u;
constexpr uint32_t Pad(int side) {
    return 0x8C1D5E04u + static_cast<uint32_t>(side) * 0x90u;
}
constexpr uint32_t kPlays = 0x68u, kClass = 0x150u;
constexpr uint32_t kInner = 0x14u, kPlaysClass = 0x0Cu, kLetGo = 8u;
struct Computer {
    uint32_t playsClass, make; // (its table comes just before the Rounder's own, kClass)
};
constexpr Computer kComputers[] = {
    {0x8C168808u, 0x8C0BA710u}, {0x8C168BD8u, 0x8C0BD3E4u}, {0x8C1692B0u, 0x8C0CA548u}, {0x8C1696C8u, 0x8C0CD7E0u},
    {0x8C169DE8u, 0x8C0DB380u}, {0x8C16A1A0u, 0x8C0DDE7Cu}, {0x8C16A818u, 0x8C0E9B48u}, {0x8C16AC0Cu, 0x8C0ECDB0u},
    {0x8C16B308u, 0x8C0F8A68u}, {0x8C16B7A0u, 0x8C0FB224u}, {0x8C16BF6Cu, 0x8C108778u}, {0x8C16C304u, 0x8C10B084u},
    {0x8C16CA18u, 0x8C122DD8u}, {0x8C16CEE8u, 0x8C1265A4u}, {0x8C16D9FCu, 0x8C1466DCu}, {0x8C16DF88u, 0x8C1499D0u},
};
// How well it plays (a byte: the board's GAME DIFFICULTY, 0 to 3, as the game begins)
constexpr uint32_t kLevel = 0x0C1CBF74u;
constexpr int kLevels = 4;
// The game's memory: R4 the heap (kept at kHeap), R5 how many bytes
constexpr uint32_t kAllocate = 0x8C0705C4u, kHeap = 0x0C1D7594u, kPlaysSize = 0xDCu;

// The board's settings as the game keeps them, there once kSettingsMark is before them (a byte each, the times 16 bits)
constexpr uint32_t kSettings = 0x0C1D1DB0u, kSettingsMark = 0x03175107u;
constexpr uint32_t kSetEvent = 0, kSetDifficulty = 1, kSetPoints = 2, kSetCpuPoints = 3, kSetTime = 4, kSetStoryTime = 6, kSetCpuTime = 8;

// The Japan-only warning's routine waits for a frame here, its phase in R14: at 3 it is over
constexpr uint32_t kWaitFrame = 0x8C0726A8u, kWarningBack = 0x8C087326u;
constexpr uint32_t kWarningOver = 3;

// The hit test: a routine that goes on for as long as the match does, and each frame calls this before it goes over its two
// lists of bodies, in the places of the board's 640 x 480 picture. A body: what it is
// and what it is tested against (each body's kind with the other's mask), its shapes, and the next body
constexpr uint32_t kTestHits = 0x8C0AB640u, kTestHitsBack = 0x8C0AFD28u;
constexpr uint32_t kBodies[] = {0x0C1D6490u, 0x0C1D6494u};
constexpr uint32_t kBodyKind = 0, kBodyMask = 4, kBodyShapeCount = 0x18, kBodyShapes = 0x1C, kBodyNext = 0x58;
// (the kinds: where a Rounder can be hit; its body, that keeps the two apart; a shot; a close attack, while it can hit)
constexpr uint32_t kIsHurt = 1, kIsPush = 2, kIsShot = 4, kIsClose = 8;
// A shape: from a point, along a line, as thick as its radius (floats)
constexpr uint32_t kShapeSize = 0x54, kShapeX = 0x0C, kShapeY = 0x10, kShapeAlongX = 0x2C, kShapeAlongY = 0x30, kShapeRadius = 0x38;
constexpr uint32_t kBodiesMost = 1024, kShapesMost = 64;

} // namespace naomicomp::senko
