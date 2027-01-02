// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The King of Fighters XI's RAM, as found (games/kofxi/PROGRESS.md says how)
#pragma once

#include <cstdint>

namespace naomicomp::kofxi {

// --- where the game is ---

// The scene (a byte) and what kind of play it belongs to (the byte after). 7 is the warning at each start, 4 the attract
// show; in a game (kind 3) 0 is the how-to-play screen, 1 the character select, 2 the leader's and the order's choice,
// 3 a match from its introduction on, 8 the winner's screen. Found by logging the match's record over whole games
constexpr uint32_t kScene = 0x8C27CB64u, kKind = 0x8C27CB65u;
constexpr uint8_t kSceneHowTo = 0, kSceneSelect = 1, kSceneOrder = 2, kSceneMatch = 3, kSceneAttract = 4, kSceneWarning = 7;
constexpr uint8_t kKindGame = 3;

// The warning's frames left (16 bits, down from about 610): at 5, the warning ended five frames on. In the task the
// warning's own scene makes, so read and written only there
constexpr uint32_t kWarningLeft = 0x8C1935E4u;
constexpr uint16_t kWarningMost = 620;

// Who is in the game (a byte each: player 1's, player 2's): 1 from the frame a Start is taken
constexpr uint32_t kPlayerIn = 0x8C27CB68u;
// The same two again (what the first two are made from every frame), and the players in as bits. All three are set where a
// match against the computer is given to a person, or that side's controls go on unread (found between a match against the
// computer and one of two players)
constexpr uint32_t kPlayerInToo = 0x8C27CB6Cu, kPlayersInBits = 0x8C27CB5Du;

// The credits (16 bits, the coin library's own): 0, 1, 2 and 3 with coins in, one less for each Start (a dozen words
// near it count the coins only, and are not less for a Start: 0x8C38C568 is one)
constexpr uint32_t kCredits = 0x8C38C542u;

// The seconds left as shown on the character select (a byte, from 20) and on the leader's and the order's (from 10)
constexpr uint32_t kSelectTime = 0x8C18EF28u, kOrderTime = 0x8C18EF2Cu;
constexpr uint8_t kSelectTimeFull = 20, kOrderTimeFull = 10;

// The match's clock (16 bits each): the seconds, and the frames of this one (from 90). The seconds are the board's own
// long ones; the developers' own switch for it is tested where it counts (0x8C0A7C48)
constexpr uint32_t kClockSeconds = 0x8C27CB78u, kClockFrames = 0x8C27CB7Au;
constexpr uint16_t kClockFull = 99, kClockFramesFull = 90;
// Frames since the players were given their controls (32 bits; 0 through the introductions, 0 again as a match begins)
constexpr uint32_t kFought = 0x8C27CB80u;
// Not 0 (a byte: 1, then 2 for two frames) while a match is set up, from its scene's first frame until the teams'
// records are made new: until then they hold the last match's
constexpr uint32_t kSettingUp = 0x8C27CB98u;

// The developers' switches (three words of 32 bits, 0 on every board; the "Debug Dip" page the program still has names
// each: its table is at 0x8C126DF8). The third's low seven bits are the characters the select screen then has besides
// its own: Gai, Hayate, Adelheid, Silber, Jazu, Shion and Magaki, left of Ash. Each bit is tested where
// the screen is made (0x8C0676C0) beside the board's own word for them (0x8C18F09A, its time release setting)
constexpr uint32_t kSwitchesThree = 0x8C35AB40u;
constexpr uint32_t kSwitchHidden = 0x7F;
// (the last two of them, the bosses no arcade player could choose)
constexpr uint32_t kSwitchBosses = 0x60;
// What the Hidden characters row's choices turn on: none, all seven (1, as the row was when it was only on or off: kept settings
// and replays say so), those without the bosses, and the bosses alone
constexpr uint32_t kHiddenChoices[] = {0, kSwitchHidden, kSwitchHidden & ~kSwitchBosses, kSwitchBosses};

// The view (signed 16 bits): its left edge, across the stage; the same and its right edge (640 on) again; and the
// limits the fighters are held in, 32 inside those. A match begins with the edge at 448; it goes to 0 on the left and
// to 896 on the right (the stage 1536 across). Found from where a waiting member is kept (0x8C0765A6: 320 outside it)
constexpr uint32_t kViewTop = 0x8C27CAAAu; // (224 with everybody on the ground)
constexpr uint32_t kViewLeft = 0x8C27CAA8u, kViewLeftAgain = 0x8C27CAB8u, kViewRight = 0x8C27CABAu;
constexpr uint32_t kLimitLeft = 0x8C27CA84u, kLimitRight = 0x8C27CA86u;
constexpr int kViewWidth = 640, kViewFirst = 448, kViewLast = 896, kLimitInside = 32;

// The stage (a byte, 0 to 8), chosen as a match is set up (0x8C0857F4) and read after: held from the select screen on, the
// match is fought on it. The names are those of the game's own "NEXT STAGE" screen
constexpr uint32_t kStage = 0x8C2179A0u;
inline constexpr const char *kStageNames[] = {"Ruins", "Temple", "Alley", "Ice Festival", "Beach", "White Town", "Aqueduct",
                                              "The Final Hall", "The Different Space"};

// --- the board's settings ---

// As the game keeps them while it runs (bytes; copied from the saved ones, 0x8C189129 on, by 0x8C0D9F10): the PLAY TIME (0
// slow to 4 fast, 2 on a new board), the DIFFICULTY (0 to 7, 3 on a new board), one always 1 (0 until they are copied),
// the VERSUS LIMIT (0 without, 1 to 3 ten to thirty wins), the LANGUAGE (0 Japanese, 1 English) and a byte of switches.
// Found from the test menu's own items, each changed and RAM compared, and the routine that copies them
constexpr uint32_t kSetPlayTime = 0x8C369E10u, kSetDifficulty = 0x8C369E11u, kSetCopied = 0x8C369E12u;
constexpr uint32_t kSetVersusLimit = 0x8C369E13u, kSetLanguage = 0x8C369E14u, kSetSwitches = 0x8C369E19u;
constexpr uint8_t kSwitchBlood = 0x01, kSwitchContinue = 0x04, kSwitchContinueService = 0x08, kSwitchHowTo = 0x40;

// --- the teams ---

// A record for each side, 0x1F8 bytes: player 1's, player 2's
constexpr uint32_t kTeams = 0x8C27CBA4u, kTeamSize = 0x1F8;
inline constexpr uint32_t Team(int side) {
    return kTeams + static_cast<uint32_t>(side) * kTeamSize;
}
// Who plays it (a byte): 1 a person, 2 the computer
constexpr uint32_t kPlayedBy = 0x0A;
constexpr uint8_t kPerson = 1;
// The match for this side (a byte): 0x55 while it is fought, then 1 for the side that won and 0 for the one that lost
constexpr uint32_t kResult = 0x06;
constexpr uint8_t kResultNone = 0x55, kResultWon = 1;
// The order (three bytes: which member is fighting, then the two waiting; 0xFF until chosen)
constexpr uint32_t kOrder = 0x28;
// The power gauge (16 bits, 112 to a stock, three stocks at most) and the skill gauge (112 to a stock, two; it fills with
// time)
constexpr uint32_t kPower = 0x38, kSkill = 0x3C;
constexpr uint16_t kStock = 112, kPowerFull = 3 * kStock, kSkillFull = 2 * kStock;
// What has been chosen (a byte): bit 0 the three characters, bit 1 the leader
constexpr uint32_t kChosen = 0x50;
constexpr uint8_t kChosenLeader = 2;
// A pointer to each member's task (three; 0 with none), whose +0x10 points to its object
constexpr uint32_t kTasks = 0x68, kTaskObject = 0x10;
// Each member's record, 0x20 bytes: its character (a byte, 0xFF until chosen), its health (16 bits, 112 full; below 0
// once knocked out), the health it can get back while it waits, its stun and its guard (112 each, down as it is hit or guards)
constexpr uint32_t kMembers = 0xFC, kMemberSize = 0x20;
constexpr uint32_t kCharacter = 0x04, kHealth = 0x08, kHealthRed = 0x0A, kStun = 0x0C, kGuard = 0x0E;
constexpr int16_t kFull = 112;
constexpr int kMembersEach = 3;

// How well the computer plays (a byte each, 0 to 7, read again as it decides: 0x8C0E5ADC, 0x8C0E5AFA; the debug page's
// "Game Level" and "Stage Level"): the board's difficulty, and one from it and how far the game has gone
constexpr uint32_t kGameLevel = 0x8C131E2Au, kStageLevel = 0x8C131E29u;

// The characters by their number, as the select screen names them (its cursor's number read under each)
inline constexpr const char *kCharacterNames[] = {
    "Ash",    "Oswald",  "Shen",  "Elisabeth", "Duo Lon", "Benimaru", "Terry",  "Kim",    "Duck King", "Ryo",
    "Yuri",   "King",    "Jenet", "Gato",      "Griffon", "Ralf",     "Clark",  "Whip",   "Athena",    "Kensou",
    "Momoko", "Vanessa", "Mary",  "Ramon",     "Malin",   "Kasumi",   "Eiji",   "K'",     "Kula",      "Maxima",
    "Kyo",    "Iori",    "Shingo", "Gai",      "Hayate",  "Adelheid", "Silber", "Jazu",   "Shion",     "Magaki"};

// --- a fighter's object (the game's own debug page names its words) ---

// Where it stands (signed 16 bits: across, and down: 672 on the ground), and the copies of the first beside it: one with
// a fraction (32 bits, the whole part in its upper half) and three without
constexpr uint32_t kAcross = 0x00, kDown = 0x02, kAcrossFine = 0x08;
inline constexpr uint32_t kAcrossCopies[] = {0x0E, 0x12, 0x3C};
// What works it (a byte): 1 its player's controls, 2 the game's computer player. Set at any moment of a match, the other
// takes over at once. Found as what differed between two matches, player 2's kPlayedBy 1 in one and 2 in the other
constexpr uint32_t kWorkedBy = 0xDD;
constexpr uint8_t kByPad = 1, kByComputer = 2;
// Its speed (32 bits, 16 of fraction) across and down, which an animation's records set too, and the ground
constexpr uint32_t kSpeedAcross = 0x18, kSpeedDown = 0x1C;
constexpr int16_t kGround = 672;
// Its size on the screen (floats, across and up: 2 here), its boxes' too
constexpr uint32_t kScaleAcross = 0x90, kScaleUp = 0x94;
// Its boxes: which of six are there (a byte, a bit each), and ten bytes for each: across (the way it looks) and up from
// its place (signed 16 bits), its kind (a byte: 0x20 on an attack's, 0x1C-0x1D the body guarding, 1-13 the body), and half
// its width and height (bytes at +7 and +8), all to be multiplied by its size. As the developers' own page of
// rectangles works them out (0x8C0907C0)
constexpr uint32_t kBoxesThere = 0x285, kBoxes = 0x314, kBoxSize = 10, kBoxKind = 4, kBoxHalfWide = 7, kBoxHalfHigh = 8;
constexpr int kBoxesMost = 6;
constexpr uint8_t kKindAttack = 0x20, kKindBodyMost = 0x0F, kKindGuarding = 0x1C, kKindGuardingLast = 0x1D;
// CTRLFLG (a byte): bit 1 looking right
constexpr uint32_t kFlags = 0x8C;
constexpr uint8_t kLooksRight = 2;
// CONDITION (16 bits): what it is doing: under 0x27 standing, walking, crouching and jumping (0x1B and 0x1C the rolls,
// 0x25 turning round), 0x27-0x36 guarding, 0x40-0x4A coming in and going out, 0x58 on attacks, 0x12A on being hit
constexpr uint32_t kCondition = 0xEC;
constexpr uint16_t kConditionRoll = 0x1B, kConditionRollBack = 0x1C, kConditionGuard = 0x27, kConditionShift = 0x40;
// ... among them, held by a throw: the punch's (C) and the kick's (D), each got out of with its own button within some ten
// frames
constexpr uint16_t kConditionThrownC = 0x190, kConditionThrownD = 0x191;
// ... and dizzy, once its stun has run out: 300 frames, a hundred with the stick and the buttons worked
constexpr uint16_t kConditionDizzy = 0x128;
// STATUS1 and STATUS2 (32 bits each)
constexpr uint32_t kStatus1 = 0x490, kStatus2 = 0x494;
constexpr uint32_t kAttacking = 0x3, kInAir = 0x3000;             // (STATUS1)
constexpr uint32_t kHit = 0x1, kGuarding = 0x200, kGuardHit = 0x400, kFrozen = 0x08000000; // (STATUS2: reeling, down included; the guard up; and
                                                                  // stopped by a hit on it; standing still at contact)
// What it is doing, by its number (16 bits: 0 standing, 1 and 2 walking, 0x51 Ash's standing A)
constexpr uint32_t kActionNumber = 0x274;

// What the game tests for hits each frame: objects (the fighters on the stage and what they have thrown, the same words
// as a fighter's) and their flags, 32 bits each, one after another, and how many (16 bits),
// put back to 0 once they have been tested (the block at kTestedDone, 0x8C0B27E0)
constexpr uint32_t kTested = 0x8C35A79Cu, kTestedCount = 0x8C35A99Cu, kTestedDone = 0x8C0B27E0u;
constexpr int kTestedMost = 64;

// How its attack has to be guarded (a byte): bit 7 crouching, bit 6 standing, else either way (7 with no attack out).
// Set on the frame its attack box comes out, the frame before it can connect. Found from eighteen attacks each guarded
// standing and crouching: the five only a crouching guard stopped had bit 7, the three only a standing one had bit 6
constexpr uint32_t kAttackGuard = 0x280;
constexpr uint8_t kGuardLow = 0x80, kGuardHigh = 0x40;
// Its animation's next frame, as an offset (32 bits) into its character's file: each frame's record begins with how long
// it stays, and its fifth byte is what kAttackGuard will be. So an attack's height is known before its box comes out.
// The files: by the character (16 bits, kCharacterOf) a place (a byte each at kFilePlaces) among records of 0x98 bytes,
// each beginning with a file's address (0x8C0BC7B8 finds one so; 0x8C082D78 reads the record)
constexpr uint32_t kNextFrame = 0x268, kCharacterOf = 0xEA;
constexpr uint32_t kFilePlaces = 0x8C35B058u, kFiles = 0x8C35B1F0u, kFileSize = 0x98, kFrameGuard = 4;

// --- its animations (games/kofxi/PROGRESS.md, "The model viewer") ---

// What steps a fighter's animation is the part of its object from kNextFrame on (0x8C0829AC, which found itself by what
// writes there: NAOMICOMP_WATCH): the next record's offset in the file, then here the counter of frames the record shown
// has been (a byte: the next is read when it reaches the record's time) and the action asked for (16 bits, 0xFFFF none;
// taken up at the next step, its number the place in the file's table of actions; 0 standing)
constexpr uint32_t kStepCounter = 0x14, kPendingAction = 0x20;
constexpr uint16_t kNoAction = 0xFFFF;
// A record begins with the frames it is shown for and its flags (0x40 and 0x80: the record after it is an earlier one,
// or itself); how long it is, and so where the next begins, is in records.h

// The first of the characters the select screen does not have by itself
constexpr int kHiddenFrom = 33;

// The buttons (the JVS bits), in the order of the cabinet's panel: A, C and E over B and D. Each was pressed alone in a match
constexpr uint16_t kA = 0x0200, kC = 0x0100, kE = 0x0080, kB = 0x0040, kD = 0x0020;
inline constexpr const char *kButtonNames[6] = {"A", "C", "E", "B", "D", ""};

} // namespace naomicomp::kofxi

namespace naomicomp {
class Naomi;
}
namespace naomicomp::colours {
struct Description;
}
namespace naomicomp::model {
struct Description;
}
namespace naomicomp::kofxi {
const model::Description &Viewer();     // the model viewer's facts (model.cpp)
const colours::Description &Colours();  // the colour editor's facts (model.cpp)
void OnBoardColours(Naomi &naomi);      // hooks the palette loader to cache all 4 sets (model.cpp)
}
