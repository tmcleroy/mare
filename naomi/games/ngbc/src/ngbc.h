// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// NeoGeo Battle Coliseum's RAM, as found (games/ngbc/PROGRESS.md says how: most of it by laying its code beside The King
// of Fighters XI's, whose engine it shares, and then seen in this game's own runs)
#pragma once

#include <cstdint>

namespace naomicomp::ngbc {

// --- where the game is ---

// The scene (a byte) and what kind of play it belongs to (the byte after): 4 the attract show (kind 0), 1 the title once
// a coin is in (kind 2); in a game (kind 3) 9 the how-to-play screens, 1 the character select, 2 the order's choice, 3 a
// match from its introduction on, 8 the winner's screen
constexpr uint32_t kScene = 0x8C3408E6u, kKind = 0x8C3408E7u;
constexpr uint8_t kSceneSelect = 1, kSceneOrder = 2, kSceneMatch = 3, kSceneAttract = 4;
constexpr uint8_t kKindGame = 3;
// What the board does, 0 until its start is over (a byte: 2 from about frame 1025)
constexpr uint32_t kStarted = 0x8C3408F2u;

// The board's start waits some 900 frames, on a black screen, for the card reader and network unit an AW-NET cabinet has
// on its serial port: fifteen tries of a second each, then it goes on without. Each try waits in a routine that has the
// time it began on the stack (32 bits), under the calls that led there (their return addresses, each at its place)
constexpr uint32_t kUnitWaitBegan = 0x8C00EEE8u;
struct Call {
    uint32_t at, returns;
};
inline constexpr Call kUnitWait[] = {{0x8C00EEDCu, 0x8C11A4C2u}, {0x8C00EEF4u, 0x8C11A2B4u}, {0x8C00EF8Cu, 0x8C118638u}};

// Who is in the game (a byte each: player 1's, player 2's): 1 from the frame a Start is taken
constexpr uint32_t kPlayerIn = 0x8C3408EAu;
// The same two again (what the first two are made from every frame), and the players in as bits. All are set where a
// match against the computer is given to a person, or that side's controls go on unread (found between a match against the
// computer and one of two players)
constexpr uint32_t kPlayerInToo = 0x8C3408EEu, kPlayersInBits[] = {0x8C3408E1u, 0x8C3408E4u, 0x8C3408E5u};

// The credits (16 bits, the coin library's own): the coins in less the Starts taken (0x8C47D888 and others near it count
// the coins only, and are not less for a Start)
constexpr uint32_t kCredits = 0x8C47D862u;

// The match's clock (16 bits each): the seconds, and the frames of this one, counted down from the word at kClockSecond
// (59: 60 a second). 300 seconds against the computer, for the whole game; 160 for two players' match
constexpr uint32_t kClockSeconds = 0x8C3408FAu, kClockFrames = 0x8C3408FCu, kClockSecond = 0x8C43C71Cu;
constexpr uint16_t kClockVersus = 160;

// A match over and fading out to the next screen (a byte): 2 (1 for a moment as it begins, else 0)
constexpr uint32_t kLeaving = 0x8C340918u;

// The developers' switches (32 bits each, 0 on every board; the "Debug Dip" page the program still has names each: its
// table is at 0x8C159EC4). "Time Stop" stops the clocks of the character select and of the order's choice
constexpr uint32_t kSwitches = 0x8C4395D0u;
constexpr uint32_t kSwitchTimeStop = 0x10;

// The characters each player cannot choose (64 bits each, one a character's number): a new board has six in it
// (0x8C0F2420 puts them there; an AW card or the board's own setting takes them out), as the developers' page has them
constexpr uint32_t kLocked = 0x8C43C75Cu, kLockedSize = 8;
constexpr uint64_t kHiddenCharacters = 1ull << 27 | 1ull << 28 | 1ull << 30 | 1ull << 34 | 1ull << 36 | 1ull << 39;

// The view (signed 16 bits, the stage's middle 0): its left and right edges, its middle, and the limits the fighters are
// held in, 64 inside the edges
constexpr uint32_t kViewLeft = 0x8C34086Cu, kViewRight = 0x8C34086Eu, kViewMiddle = 0x8C34087Cu;
constexpr uint32_t kLimitLeft = 0x8C340834u, kLimitRight = 0x8C340836u;
// (the least and the most kViewMiddle can be, by the stage: 443 either way, 880 on Neo-Dio's, Shishioh's and Goodman's)
constexpr uint32_t kMiddleLeast = 0x8C3408B0u, kMiddleMost = 0x8C3408B2u;
constexpr int kViewHalf = 320, kLimitInside = 64, kStagePast = 5; // (and how far past the view's own ends a stage is drawn)

// The camera, as the game's library has it once a step is drawn: four rows of four floats (a place is a row before them), then at
// kLens how many columns and rows (this one below 0) an unit across is an unit away. It is tipped down a little, and goes back
// as the fighters part (the view is then up to 788 across, not 640). The fighters are at kDepth, 240 up from where they are
// counted: (x, y - 240, kDepth, 1) by the matrix gives how far across, up and away (below 0). Seen: the rectangles the developers'
// "Rect" switch draws for the boxes (bit 0x800 of 0x8C4395D0), near and far, at both ends, are where this puts them to 0.04
// of a column
constexpr uint32_t kCamera = 0x8C00F080u, kLens = 0x8C00F0E0u;
constexpr float kDepth = -812.0f, kCameraRow = 240.0f;

// The stage (a byte), chosen as a match is set up (0x8C09A4DC) and read after
constexpr uint32_t kStage = 0x8C2BFD7Cu;
// (each held through a session's match and seen: 0 to 7, the same eight at another hour or in other colours, which the
// game itself keeps for later in a game against the computer, and its four bosses'. Named for what they show; the
// developers' names are in the "STAGE SELECT" page's table, 0x8C141E04)
inline constexpr const char *kStageNames[] = {
    "Castle", "Cool Cool Town", "Boneyard", "Antenna", "Last Resort", "SNK Planet", "Columns", "Stone Face",
    "Castle, night", "Cool Cool Town, night", "Boneyard, night", "Antenna, grey", "Last Resort, blue", "SNK Planet, dark", "Columns, night", "Stone Face, red",
    "Mizuchi's", "Neo-Dio's", "Shishioh's", "Goodman's"};

// --- the board's settings ---

// As the game keeps them while it runs (bytes; copied from the saved ones, 0x8C1B2739 on, by 0x8C0F24E4 on the frame the
// board's start ends, kStarted): PLAY TIME (0 normal, 1 a little fast, 2 fast, 3 slow, 4 a little slow), DIFFICULTY (0 to
// 6, 3 on a new board; read as each game begins), VERSUS LIMIT (0 without, 1 to 3 ten to thirty wins, 4 one win), the
// LANGUAGE (0 Japanese, 1 English, 2 Spanish; 1 seen in the how-to-play screens) and a byte of switches. The values and
// their words: the settings page's own drawing, 0x8C06E93C on
constexpr uint32_t kSetPlayTime = 0x8C43C708u, kSetDifficulty = 0x8C43C709u;
constexpr uint32_t kSetVersusLimit = 0x8C43C70Bu, kSetLanguage = 0x8C43C70Cu, kSetSwitches = 0x8C43C70Fu;
constexpr uint8_t kSwitchBlood = 0x01, kSwitchContinue = 0x04, kSwitchContinueService = 0x08, kSwitchHowTo = 0x40;
// A second of the match's clock in frames less one, by PLAY TIME (the game's table at 0x8C162532; kClockSecond has it)
inline constexpr uint16_t kClockSeconds60[] = {59, 49, 39, 79, 69};

// The order's choice (32 bits): bit 0 once player 1 has made it, bit 1 player 2
constexpr uint32_t kOrdersChosen = 0x8C43C788u;

// --- the teams ---

// A record for each side, 0x1B0 bytes: player 1's, player 2's
constexpr uint32_t kTeams = 0x8C340924u, kTeamSize = 0x1B0;
inline constexpr uint32_t Team(int side) {
    return kTeams + static_cast<uint32_t>(side) * kTeamSize;
}
// How many of its two characters are chosen (a byte)
constexpr uint32_t kChosen = 0x05;
// The match for this side (a byte): 0xFF before it, 0 while it is fought, 1 for the side that won
constexpr uint32_t kResult = 0x06;
constexpr uint8_t kResultWon = 1;
// Who plays it (a byte): 1 a person, 2 the computer
constexpr uint32_t kPlayedBy = 0x0A;
constexpr uint8_t kPerson = 1;
// The order (two bytes: which member is fighting, and the other; 0xFF until the order's choice is over)
constexpr uint32_t kOrder = 0x26;
// Frames until the waiting member is ready for a double assault (16 bits: 1200 from the match's start and from each tag)
constexpr uint32_t kAssaultWait = 0x2A;
// Whether each member may take part in one (16 bits each: 0 for some 760 frames after it has)
constexpr uint32_t kMayAssault = 0x2C;
// The power gauge (32 bits, the whole part in the upper half: 37 to a stock, three at most)
constexpr uint32_t kPower = 0x34;
constexpr uint32_t kPowerFull = 0x6F0000;
// A pointer to each member's task (two; 0 until the players have their controls, then again once the match is over), whose
// +0x10 points to its object
constexpr uint32_t kTasks = 0x58, kTaskObject = 0x10;
// Each member's record, 0x1C bytes: its character (a byte), its health (16 bits, 224 full; below 0 once knocked out), the
// health it can get back while it waits, and its guard (224, down as it guards; crushed at 0). The word at +0x0C, The King of
// Fighters XI's stun, stayed 224 through 36,000 frames of fighting, and with 1 put there and more hits: nobody is dizzy here
constexpr uint32_t kMembers = 0xE0, kMemberSize = 0x1C;
constexpr uint32_t kCharacter = 0x04, kHealth = 0x08, kHealthRed = 0x0A, kGuard = 0x0E;
constexpr int16_t kFull = 224;
constexpr int kMembersEach = 2;

// The characters by their number, as the select screen names them
inline constexpr const char *kCharacterNames[] = {
    "Yuki",      "Ai",       "Kyo",      "Iori",      "Mr. Karate", "Terry",       "Haohmaru", "Genjyuro", "Kaede",   "Moriya",
    "K'",        "Rock",     "Mai",      "Shermie",   "Geese",      "Mr. Big",     "Nakoruru", "Hotaru",   "Washizuka", "Kim",
    "Akari",     "Shiki",    "Hanzo",    "Fuuma",     "Mudman",     "Tung",        "Marco",    "Mars People", "Shishioh", "Cyber Woo",
    "Athena",    "Kisarah",  "Chonrei",  "Chonshu",   "Neo-Dio",    "Asura",       "Mizuchi",  "Robert",   "Lee",     "Goodman"};

// How well the computer plays (a byte each, 0 to 7: the debug page's "Game Level" and "Stage Level")
constexpr uint32_t kGameLevel = 0x8C163E8Eu, kStageLevel = 0x8C163E8Du;

// --- a fighter's object (the game's own debug page names its words) ---

// Where it stands (signed 16 bits: across, 0 the stage's middle, and down: 218 on the ground), and the copies of the
// first beside it: one with a fraction (32 bits, the whole part in its upper half) and three without
constexpr uint32_t kAcross = 0x00, kDown = 0x02, kAcrossFine = 0x08;
inline constexpr uint32_t kAcrossCopies[] = {0x0E, 0x12, 0x3C};
// What works it (a byte): 1 its player's controls, 2 the game's computer player
constexpr uint32_t kWorkedBy = 0xDD;
constexpr uint8_t kByPad = 1, kByComputer = 2;
// Its size on the screen (floats, across and up: 2 here), its boxes' too
constexpr uint32_t kScaleAcross = 0x90, kScaleUp = 0x94;
// Its boxes: which of them are there (a byte, a bit each), and ten bytes for each: its kind (a byte: 0x20 on an attack's,
// 1 and 2 the head and the body; seen on fighters: 1-6 and 0x0A-0x0D the body, 0x1C and 0x1D the body guarding, 0x20-0x23, 0x50, 0x7E
// and 0x7F attacks, 0x70 and 0x71 others), across (the way it looks) and up from its place (signed 16 bits at +4 and
// +6), and half its width and height (bytes at +8 and +9), all to be multiplied by its size. As the developers' own page of
// rectangles works them out (0x8C098EE8)
constexpr uint32_t kBoxesThere = 0x27D, kBoxes = 0x318, kBoxSize = 10, kBoxKind = 0, kBoxAcross = 4, kBoxUp = 6, kBoxHalfWide = 8, kBoxHalfHigh = 9;
constexpr int kBoxesMost = 6;
constexpr uint8_t kKindAttack = 0x20, kKindBodyMost = 0x0F, kKindGuarding = 0x1C, kKindGuardingLast = 0x1D;
// CTRLFLG (a byte): bit 1 looking right, bit 0 upside down (its boxes too: 0x8C098F9C)
constexpr uint32_t kFlags = 0x8C;
constexpr uint8_t kLooksRight = 2, kUpsideDown = 1;
// CONDITION (16 bits): what it is doing
constexpr uint32_t kCondition = 0xEC;
constexpr uint16_t kConditionRoll = 0x1B, kConditionRollBack = 0x1C, kConditionGuard = 0x27, kConditionShift = 0x40;
// ... among them: 0xB0 the throw (C and D together, "BODY TOSS") trying, 0xB2 throwing; 0x1B0 to 0x1B4 held and thrown by one
// (seen: 0x1B0 for 46 frames, 0x1B2, 0x1B3, 0x1B4, then 0x149 on the ground), 0x140 out of it with C and D together; 0x146
// rolling away as it lands, 0x188 knocked down
constexpr uint16_t kConditionThrown = 0x1B0, kConditionThrownLast = 0x1B4;
// STATUS1 and STATUS2 (32 bits each)
constexpr uint32_t kStatus1 = 0x494, kStatus2 = 0x498;
constexpr uint32_t kAttacking = 0x3, kInAir = 0x3000;             // (STATUS1)
constexpr uint32_t kHit = 0x1, kGuarding = 0x200, kGuardHit = 0x400, kFrozen = 0x00800000; // (STATUS2: reeling, down included; the guard up; and
                                                                  // stopped by a hit on it)

// What it is doing, by its number (16 bits: 0 standing, 0x4C Yuki's standing A)
constexpr uint32_t kActionNumber = 0x26C;

// What the game tests for hits each frame: objects (the fighters on the stage and what they have thrown, the same words
// as a fighter's) and their flags, 32 bits each, one after another, and how many (16 bits), put back to 0 once they have
// been tested (the block at kTestedDone)
constexpr uint32_t kTested = 0x8C439334u, kTestedCount = 0x8C439534u, kTestedDone = 0x8C0CA6C4u;
constexpr int kTestedMost = 64;

// How its attack has to be guarded (a byte): bit 7 crouching, bit 6 standing, else either way (7 with no attack out)
constexpr uint32_t kAttackGuard = 0x278;
constexpr uint8_t kGuardLow = 0x80, kGuardHigh = 0x40;
// Its animation's next frame, as an offset (32 bits) into its character's file: each frame's record begins with how long
// it stays, and its fifth byte is what kAttackGuard will be. So an attack's height is known before its box comes out.
// The files: by the character (16 bits, kCharacterOf) a place (a byte each at kFilePlaces) among records of 0x98 bytes,
// each beginning with a file's address (0x8C0D3A40 finds one so; 0x8C092C24 reads the record)
constexpr uint32_t kNextFrame = 0x260, kCharacterOf = 0xEA;
constexpr uint32_t kFilePlaces = 0x8C439610u, kFiles = 0x8C439728u, kFileSize = 0x98, kFrameGuard = 4;

// --- its animations (games/ngbc/PROGRESS.md, "The model viewer"; The King of Fighters XI's engine: kofxi.h) ---

// The stepper's words, from kNextFrame on: the counter of frames the record shown has been (a byte), the action asked for
// (16 bits, 0xFFFF none; 0 standing). A record's sizes: games/kofxi/src/records.h
constexpr uint32_t kStepCounter = 0x14, kPendingAction = 0x20;
constexpr uint16_t kNoAction = 0xFFFF;
// A fighter's speed (32 bits, 16 of fraction) across and down, and the ground
constexpr uint32_t kSpeedAcross = 0x18, kSpeedDown = 0x1C;
constexpr int16_t kGround = 218;
// On the select screen: the character player 1's cursor is on (16 bits), which the button takes, whoever it is (hidden
// ones too, with no unlocking); and in a team's block, how many it has taken
constexpr uint32_t kHovered = 0x8C1B9758, kPicks = 5;
// The first of the hidden characters' numbers
constexpr int kHiddenFrom = 27;

// The buttons (the JVS bits), in the order of the cabinet's panel: A, C and E over B and D
constexpr uint16_t kA = 0x0200, kC = 0x0100, kE = 0x0080, kB = 0x0040, kD = 0x0020;
inline constexpr const char *kButtonNames[6] = {"A", "C", "E", "B", "D", ""};

} // namespace naomicomp::ngbc

namespace naomicomp {
class Naomi;
}
namespace naomicomp::colours {
struct Description;
}
namespace naomicomp::model {
struct Description;
}
namespace naomicomp::ngbc {
const model::Description &Viewer();     // the model viewer's facts (model.cpp)
const colours::Description &Colours();  // the colour editor's facts (model.cpp)
void OnBoardColours(Naomi &naomi);      // hooks the palette loader to cache all 4 sets (model.cpp)
}
