// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The King of Fighters Neowave's RAM, as found (games/kofnw/PROGRESS.md says how). The match is KOF 2002's own program
// carried over from the Neo Geo, so a fighter's record is laid out as it is there
#pragma once

#include <cstdint>

namespace naomicomp::kofnw {

// --- where the game is ---

// 4 while the character select runs, 0 from its end on (KOF 2002's 10A784)
constexpr uint32_t kSelecting = 0x8C3AA444u;
constexpr uint8_t kSelectRuns = 4;
// The select's modes (Super Cancel, Guard Break, MAX2): bit 3 while they are still to be chosen (nobody chooses a
// character before both have), and who has chosen one (bit 0 player 1, bit 1 player 2)
constexpr uint32_t kSelectState = 0x8C3AA440u, kModesChosen = 0x8C3AE4C0u;
constexpr uint8_t kModesToCome = 0x08;
// Who is in the game (bit 0 player 1, bit 1 player 2)
constexpr uint32_t kPlayersIn = 0x8C3AA469u;
// The stage (a byte): 0xFF as the character select ends, chosen as the order's screen does, read as the match is set up
constexpr uint32_t kStage = 0x8C3AA460u;
constexpr const char *kStageNames[] = {"Bridge", "Rail yard", "Harbour", "Clock tower", "Garden", "Temple", "Boiler room", "Hall"};
// The players have their controls (bit 0x40), and the round is decided (not 0: knocked out, or time over)
constexpr uint32_t kControls = 0x8C3AA4A3u, kRoundOver = 0x8C3AA49Fu;
constexpr uint8_t kControlsGiven = 0x40;
// The match's clock (a byte each): the seconds in BCD, the frames of this one, and the frames a second is given (the
// test menu's TIME: 50 on a new board)
constexpr uint32_t kClock = 0x8C3AA49Cu, kClockFrames = 0x8C3AA49Du, kClockSecond = 0x8C3AA49Eu;
constexpr uint8_t kClockFull = 0x60;

// The character select's time left (16 bits, 64 to the digit shown). The order's screen counts in a task of its own, the
// one whose routine is kOrderTimer, at +D4 (16 bits, one less every other frame; nothing shows it): at 0 the game fills
// the order in. (The word at 0x8C3AE510 stops both too, but it is the developers' own display's switch)
constexpr uint32_t kSelectTime = 0x8C3AB230u;
constexpr uint16_t kSelectTimeFull = 8 * 64 + 32;
constexpr uint32_t kTasks = 0x8C39C6A4u, kTaskSize = 0x208, kOrderTimer = 0x8C1E6BCEu, kOrderTime = 0xD4;
constexpr int kTasksMost = 24;
constexpr uint16_t kOrderTimeFull = 600;

// The credits (32 bits, the coin library's own)
constexpr uint32_t kCredits = 0x8C2F8F70u;

// --- the teams, 0x30 bytes a side ---

constexpr uint32_t kTeams = 0x8C3AA4B4u, kTeamSize = 0x30;
constexpr uint32_t Team(int side) {
    return kTeams + static_cast<uint32_t>(side) * kTeamSize;
}
constexpr int kMembersEach = 3;
// How many of its members are beaten (3: the match is over); the three picks (0xFF until made); and the order they fight
// in (0xFF until chosen: 0 to 2, a pick's place)
constexpr uint32_t kLost = 0x03, kPicks = 0x04, kOrder = 0x18;

// --- the fighters: one record a side, the member that is on ---

constexpr uint32_t kFighters = 0x8C3A7D74u, kFighterSize = 0x208;
constexpr uint32_t Fighter(int side) {
    return kFighters + static_cast<uint32_t>(side) * kFighterSize;
}
// Where it is: across the stage (16.16: the whole part two bytes on), the height above the ground (the same), and on the
// screen (16 bits each, the Neo Geo's 320 by 224 picture, 220 the ground)
constexpr uint32_t kAcross = 0x18, kAcrossWhole = 0x1A, kUpWhole = 0x22, kScreenAcross = 0x24, kScreenDown = 0x26;
constexpr uint32_t kFacing = 0x38; // (bit 0: looks right)
constexpr uint32_t kActionNumber = 0x72;
constexpr uint16_t kActionDizzyFirst = 0x130, kActionThrownFirst = 0x1A0, kActionThrownLast = 0x1AF;
// The boxes: which of the four there are (a bit each; bit 0 is taken away once the attack has landed), and each, 5 bytes: its
// kind, its middle across and up from the fighter (signed; across as for one looking left), half its width and height
constexpr uint32_t kBoxesThere = 0x7C, kBoxes = 0x90, kBoxSize = 5;
constexpr uint32_t kPushBox = 0xA4, kThrowBox = 0x188, kThrowBoxThere = 0x192, kThrownBox = 0x18D;
// (the lines are the Neo Geo's, whose picture begins at its line 16; here it is shown 8 lines down, between the black borders. Seen
// on Athena's ball: with 16 its box was 8 lines above it)
constexpr int kPictureTop = 16 - 8;
// How the attack out has to be guarded: standing (an overhead), crouching (a low one); neither: either
constexpr uint32_t kAttackGuard = 0x7E;
constexpr uint8_t kGuardHigh = 0x08, kGuardLow = 0x04;
// What it is doing, a byte of bits each
constexpr uint32_t kDoing0 = 0xE0, kDoing1 = 0xE1, kDoing2 = 0xE2, kDoing3 = 0xE3, kMayStart = 0xF4;
constexpr uint8_t kRolling = 0x10;                                // (of kDoing0)
constexpr uint8_t kAttacking = 0x01, kInAir = 0x02;               // (of kDoing1)
constexpr uint8_t kGuardHit = 0x20, kThrowing = 0x40, kReeling = 0x60; // (of kDoing2)
constexpr uint8_t kKnockedDown = 0x10;                            // (of kDoing3)
constexpr uint8_t kMayAttack = 0x01;                              // (of kMayStart: free to act)
constexpr uint32_t kHealth = 0x138, kStun = 0x13E, kGuard = 0x146; // (16 bits each)
constexpr int16_t kFull = 0x66;
constexpr uint32_t kSide = 0x171; // (bit 0: player 2's; bit 7: the computer plays it)
constexpr uint8_t kComputer = 0x80;
constexpr uint32_t kHitCount = 0x1B0; // (reeling, the combo going on)
constexpr uint32_t kStocks = 0x1E3;
// How many stocks each mode has, 16 bits each (Super Cancel 3, Guard Break 2, MAX2 1: the first row of the modes' table, which
// 0x8C03EAF0 reads), and each member's mode, a byte each, four to a side. What the game itself fills the gauge to
constexpr uint32_t kModeStocks = 0x8C2F1144u, kMemberModes = 0x8C319A6Cu;
constexpr uint32_t kModes = 3, kMemberModesEach = 4;

// --- the boxes as the game tests them ---

// The routine that tests every attack against every fighter, its two lists (attackers and what can be hit) made just
// before: how many (16 bits), and each as a 16-bit place from kObjects. Counted away again by the frame's end
constexpr uint32_t kBoxTest = 0x8C085BDEu;
constexpr uint32_t kAttackers = 0x8C3ABBD4u, kAttackersCount = 0x8C3ABCD4u, kObjects = 0x8C39C6A4u;
constexpr int kAttackersMost = 32;
// Each kind of box, from 1: KOF 2002's
enum BoxIs : uint8_t { kIsHurt, kIsGuard, kIsAttack, kIsShotHurt };
constexpr BoxIs KindIs(uint8_t kind) {
    return kind == 23            ? kIsHurt
           : kind <= 9           ? kIsHurt
           : kind <= 11          ? kIsGuard
           : kind >= 58          ? kIsShotHurt
           : kind >= 56          ? kIsGuard
                                 : kIsAttack;
}

// --- the view, 320 wide, and the stage's ends ---

constexpr uint32_t kViewLeft = 0x8C3AAD2Eu, kViewLeftAgain[] = {0x8C3AAD76u, 0x8C3AD7F6u};
constexpr int kViewWidth = 320, kViewHeight = 240, kViewLast = 448, kViewFirst = 224, kLimitInside = 32;

// --- the board's settings, as the game keeps them while it runs ---

// The test menu's DIFFICULTY (0 to 7; twice), TIME (0 to 5: 40 to 90 frames a second of the clock), WINNING LIMITS, and
// the LANGUAGE of the board's own settings (0 Japanese, 1 English, 2 Spanish), read for each screen
constexpr uint32_t kSetDifficulty = 0x8C3AE5E2u, kSetDifficultyAgain = 0x8C3ADA37u, kSetTime = 0x8C3AE5E3u;
constexpr uint32_t kSetWinLimit = 0x8CDCF622u, kSetLanguage = 0x8CE08BEEu;
// (3 once the game has read them)
constexpr uint32_t kSetRead = 0x8C3AE5E4u;

// --- names ---

constexpr const char *kButtonNames[5] = {"A", "C", "E", "B", "D"};
constexpr uint16_t kA = 0x0200, kC = 0x0100, kE = 0x0080, kB = 0x0040, kD = 0x0020;

// The characters by number: the select's 36, and those it never shows
constexpr const char *kCharacterNames[] = {
    "Kyo",     "Benimaru", "Goro",   "Terry",    "Andy",  "Joe",     "Kim",      "Chang",  "Choi",   "Athena", "Kensou",
    "Chin",    "Leona",    "Ralf",   "Clark",    "Ryo",   "Robert",  "Takuma",   "Mai",    "Yuri",   "May Lee", "Iori",
    "Mature",  "Vice",     "Yamazaki", "Mary",   "Billy", "Yashiro", "Shermie",  "Chris",  "K'",     "Maxima", "Whip",
    "Vanessa", "Ramon",    "Seth",   "Kula",     "K9999", "Angel",   "Omega Rugal", "KUSANAGI", "?",  "?",     "?",
    "?",       "?",        "Shingo", "King",     "Jhun",  "Saisyu",  "Young Geese"};

// Hidden characters: whose place on the select each is chosen from, E held (the select itself has no use for it)
struct Hidden {
    uint8_t from, to;
};
constexpr Hidden kHiddenFrom[] = {
    {0x00, 0x28}, // Kyo: KUSANAGI
    {0x1E, 0x25}, // K': K9999
    {0x24, 0x26}, // Kula: Angel
    {0x20, 0x21}, // Whip: Vanessa
    {0x1F, 0x23}, // Maxima: Seth
    {0x05, 0x22}, // Joe: Ramon
    {0x07, 0x06}, // Chang: Kim
    {0x13, 0x14}, // Yuri: May Lee
    {0x17, 0x27}, // Vice: Omega Rugal
    {0x1A, 0x32}, // Billy: Young Geese
};

} // namespace naomicomp::kofnw
