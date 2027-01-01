// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Samurai Shodown VI's RAM, as found (games/samsptk/PROGRESS.md says how)
#pragma once

#include <cstdint>

namespace naomicomp::samsptk {

// --- where the game is ---

// The screen: the address (32 bits) of the routine the game runs each frame for it, set as the fade to it is over. Found
// by logging it over whole games beside pictures
constexpr uint32_t kScreen = 0x8C2BA43Cu;
constexpr uint32_t kScreenWarning = 0x8C0C6826u, kScreenSelect = 0x8C04727Cu, kScreenSpirits = 0x8C04A0FCu, kScreenBattle = 0x8C04ED90u;

// The warning's frames so far (32 bits); as it is kWarningLast, the title comes at once if a credit is in (0x8C0C688E)
constexpr uint32_t kWarningCount = 0x8C1E1280u, kWarningLast = 600;

// The game's own record of itself (its debug lines name it g_GameData): the kind of game (32 bits: 1 player 1 against the
// computer, 2 player 2 against it, 3 the two players), then the stage
constexpr uint32_t kGameMode = 0x8C2F7CE4u, kStage = 0x8C2F7CE8u;
constexpr uint32_t kModeVersus = 3;
// Between two players the stage is one of the first ten at random, from this routine, called for nothing else
constexpr uint32_t kPicksStage = 0x8C04F068u;
// The stages, 0 to 11, by what each shows (the game's own names for them are not known)
inline constexpr const char *kStageNames[] = {"White House", "Snow village", "Theater", "Night festival", "Harbor", "Halloween town",
                                              "Dragon festival", "Savanna", "Machu Picchu", "Castle", "Castle at night", "Hell"};

// The credits (16 bits, the coin library's own): one less for each Start
constexpr uint32_t kCredits = 0x8C3F69C2u;

// --- the choice screens ---

// The frames gone by on the character select or the spirit select (32 bits; what is shown is the seconds left of 30 or
// 20). Neither takes a button in its first second or so: held no lower than kSelectHeld
constexpr uint32_t kSelectCount = 0x8C18ADA8u, kSelectHeld = 120;
// Each player's record of what was chosen (44 bytes: its character first; +0x10 not 0 once it is chosen)
constexpr uint32_t kChoices = 0x8C2BA4FCu, kChoiceSize = 44, kChosenCharacter = 0x10;
// How far each player is on the spirit select (32 bits each: 2 choosing, 9 the items asked of who chose last, 10 and up done)
constexpr uint32_t kSpiritStep = 0x8C2F829Cu;
constexpr uint32_t kSpiritDone = 10;
// The character select's list: characters (32 bits each), and for each player the places in it (32 bits each) of the
// squares it shows, in columns of six; the place kRandomPlace is the one at random. The first square's character says the
// list is there
constexpr uint32_t kList = 0x8C2F7E00u, kSquares = 0x8C2F7EC8u, kSquaresSize = 0xC8;
constexpr uint32_t kListFirst = 0x1F, kRandomPlace = 41;
// ... and the squares of the two hidden characters: Purple Nakoruru's own (a new board has the one at random there, by its
// setting at 0x8C2BA31E), and for Demon Gaoh, who has no square of his own, the last, at random otherwise. He cannot be chosen as the others are (the
// game stops for good, why is not known): his square stays the one at random to the game, and he is put in the place of
// who it picks (kPickedAtRandom of the player's record is 1 then)
constexpr uint32_t kPurpleSquare = 36, kDemonSquare = 41, kPurple = 0x2A, kDemon = 0x2B, kPickedAtRandom = 0x24;
// As one is chosen the game loads their picture (the routine at kLoadsPicture) and then calls their name (from kCallsName on),
// each by the character in the player's record: Demon Gaoh is put there for the first and Gaoh for the second, whose name it is
constexpr uint32_t kLoadsPicture = 0x8C046E60u, kCallsName = 0x8C0479D8u, kGaoh = 0x1A;

// --- the battle ---

// Pointers to the battle's record and to the two players' (kPlayerSize apart), 0 until the first battle
constexpr uint32_t kBattle = 0x8C18C594u, kPlayers = 0x8C18C59Cu, kPlayerSize = 0xF14;

// The battle's: what the round is at (32 bits: 2 the introduction, 3 fought, 4 and up won), and its clock (32 bits: the frames
// left in the upper 24, 90 to a second shown)
constexpr uint32_t kRoundStep = 0x00, kClock = 0x110;
constexpr uint32_t kRoundFought = 3, kClockSecond = 90 << 8;
// The seconds of a round: the board's PLAY TIME (a byte: 0 is 60, 1 is 90: 0x8C03B70E)
constexpr uint32_t kPlayTime = 0x8C2BA2EFu;
// The view: its middle across the stage (floats, the same twice), its left and right edges (32 bits). The stage is 640
// across, the view 320; a round begins with the view in the middle and the players at 240 and 400, and nobody goes nearer to
// the stage's ends than kLimitInside
inline constexpr uint32_t kViewMiddles[] = {0x34, 0x50};
constexpr uint32_t kViewLeft = 0x40, kViewRight = 0x44;
constexpr float kViewWidth = 320.0f, kViewFirst = 0.0f, kViewStart = 160.0f, kViewLast = 320.0f, kLimitInside = 34.0f;
constexpr float kStartLeft = 240.0f, kStartRight = 400.0f;
// A record for each side: the rounds it has won, and how many win the match (32 bits each)
constexpr uint32_t kSides = 0x250, kSideSize = 0xFC, kRoundsWon = 0x28, kRoundsNeeded = 0x2C;

// A player's: pointers to its sprite's record and to the other player's
constexpr uint32_t kSprite = 0x00;
// Its spirit (32 bits, 0 to 5: Rage, True, Slash, Heaven, Zero and Sword, by the sign on the spirit select), then its rage: what it is at (32 bits), how much (32 bits, in 256ths, kRageMost full), and
// what raging takes off it each frame (32 bits: 0x47 for Yoshitora and most)
constexpr uint32_t kSpirit = 0x108, kRageStep = 0x118, kRage = 0x11C, kRageDrain = 0x120;
constexpr uint32_t kRageFilling = 0, kRageRaging = 1, kRageSpent = 3, kRageMost = 0xB800, kRageDrainUsual = 0x47;
// With the Zero spirit, whether its State of Nothingness can still be had (32 bits: 0 as a match begins, 4 once it or a
// rage explosion has been used)
constexpr uint32_t kNothingness = 0x134, kNothingnessThere = 0, kNothingnessSpent = 4;
// Its weapon gauge and the most of it (32 bits each, in 256ths): what its slashes take off as they hit, back with time
constexpr uint32_t kWeapon = 0x12C, kWeaponMost = 0x130;
// Who works it (32 bits): 0 its player's controls, 1 the game's computer player. Set at any moment of a round, the other
// takes over at once. Found from what the battle is set up with: 0 and 1 for player 2 between two players and against the
// computer, and here after
constexpr uint32_t kWorkedBy = 0xA10;
constexpr uint32_t kByPad = 0, kByComputer = 1;
// What it is doing. Its stance (32 bits, a bit each: 1 standing, 2 crouching, 4 and 8 walking, 0x10 to 0x40 jumping, 0x80
// running, 0x400 landing; none while the computer has it stand); its state (32 bits: kAttacking a slash, a kick or a special; kGuarding ready to guard or
// guarding; kHit reeling, down included; kInAir; kStopped at contact); the routine that works it (32 bits; 0 in its own
// hands); and what that is (32 bits: 1 something of its own, 2 a reaction to the other player)
constexpr uint32_t kStance = 0x158, kState = 0x22C, kRoutine = 0x250, kDoing = 0x254;
constexpr uint32_t kStanceFree = 0x1 | 0x2 | 0x4 | 0x8 | 0x80 | 0x400, kStanceJump = 0x10 | 0x20 | 0x40;
constexpr uint32_t kAttacking = 0x1, kGuarding = 0x2, kHit = 0x4, kInAir = 0x30, kStopped = 0x100;
constexpr uint32_t kDoingOwn = 1, kDoingReaction = 2;
constexpr uint32_t kRoutineHeld = 0x8C072146u; // (held by a throw)
// Its health and the most of it (32 bits, 200)
constexpr uint32_t kHealth = 0xA20, kHealthMost = 0xA24;
constexpr int kFull = 200;

// A sprite's character (32 bits), and the names by it: the program's own list, 40 and 41 without files on the cart
constexpr uint32_t kCharacter = 0x14;
inline constexpr const char *kCharacterNames[] = {
    "Haohmaru", "Nakoruru", "Rimururu", "Hanzo", "Galford", "Kyoshiro", "Ukyo", "Genjuro", "Basara", "Shizumaru",
    "Gaira", "Amakusa", "Jubei", "Zankuro", "Charlotte", "Tam Tam", "Kazuki", "Sogetsu", "Rasetsumaru", "Rera",
    "Enja", "Suija", "Yoshitora", "Yunfei", "Mina", "Kusaregedo", "Gaoh", "Mizuki", "Yumeji", "Sankuro", "Andrew",
    "Iroha", "Ocha-Maro", "Sugoroku", "Cham Cham", "Gen-An", "Earthquake", "Sieger", "Wan-Fu", "Nicotine",
    "Kim Ungche", "Rasetsu Galford", "Purple Nakoruru", "Demon Gaoh"};

// A sprite's: whose side it is on (32 bits), the number of what it is doing (32 bits), where it stands (floats: across the
// stage, and up from the ground)
constexpr uint32_t kSide = 0x10, kAction = 0x24, kAcross = 0x40, kUp = 0x44;
// Its picture now: a pointer into its animation's frames, kFrameSize bytes each, one after another. A frame's word at
// kFrameFlags has kFlagLow or kFlagHigh for an attack to be guarded crouching or standing. Found from fourteen attacks each
// guarded standing and crouching: the four only a crouching guard stopped have the one, the jumping ones the other
constexpr uint32_t kFrame = 0xBC, kFrameSize = 60, kFrameFlags = 0x10;
constexpr uint16_t kFlagLow = 0x400, kFlagHigh = 0x200;
// The numbers under this are standing, turning, crouching, rising and walking
constexpr uint32_t kActionsFree = 0x0E;
// ... these getting up, and recovering as it lands; and between these two the reactions to the other player (the specials are from 0x200 on). On the frame a
// reaction (or an attack) ends its number is still there with no routine, and a button pressed then is lost: it is taken from
// the next one on. (Pressed on each frame around it, after a hit and after a guard)
constexpr uint32_t kActionRising = 0x2E, kActionRisen = 0x34, kActionRecover = 0x46;
constexpr uint32_t kActionsReaction = 0x110, kActionsReacted = 0x1A0;
// ... and this reaching out to throw (medium and strong slash together): three frames on it has the other, who can only
// get out of it by reaching out too before that, and nobody has been caught from further away than kThrowReach
constexpr uint32_t kActionThrow = 0xE6;
constexpr float kThrowReach = 70.0f;

// --- the animations (the model viewer: model.cpp) ---

// A sprite is drawn from a frame of an action: the action (32 bits, kAction), the frame's number in it (32 bits) and its
// clock (32 bits, in 256ths of a tick). The stepper (0x8C041E42) adds to the clock, takes the next frame when it passes
// the frame's ticks (16 bits at kFrameTicks of the frame) and puts the picture up (0x8C042000) only if the number
// changed. A frame is found (0x8C042544) by the side: its frames at kFrameBases (a pointer a side), an action's first at
// kActionStarts (16 bits an action, 0x1800 bytes a side) and how many it has at kActionCounts (a byte each, likewise)
constexpr uint32_t kNumber = 0x28, kClockRun = 0x2C, kFrameTicks = 0x34;
constexpr uint32_t kFrameBases = 0x8C2D8DA4u, kActionStarts = 0x8C2CE5A4u, kActionCounts = 0x8C2CF5A4u;
constexpr int kActions = 0x800;

// What the game tests for hits each frame: how many (32 bits), and pointers to them: the players' sprites, what they have
// thrown and the like (0x8C05C704 puts one in, 0x8C05C6FC begins again)
constexpr uint32_t kTestedCount = 0x8C2F89D8u, kTested = 0x8C2F89DCu;
constexpr int kTestedMost = 48;
// A sprite's boxes: how many (a byte), and a pointer to their numbers (16 bits each) in its character's list, 16 bytes a box:
// its kind in the top six bits of its first word (32 bits), two corners from 6 on (signed 16 bits each: across and up from the
// sprite's place, the first turned round when it looks left). The lists: a pointer for each side (32 bits each)
constexpr uint32_t kBoxCount = 0xBA, kBoxNumbers = 0xBC, kBoxLists = 0x8C2D8DCCu, kOwner = 0x0C;
// What a kind of box is to the test (a byte each, two apart): 5 a body, 2, 3 and 11 an attack (11 the light first hit of some
// specials: in random play all 117 hits had one of the three over a body as they landed, 27 of them only that one), 7 what a throw catches, 4 a throw,
// 0 what keeps the players apart
constexpr uint32_t kKinds = 0x8C18F044u, kKindsMost = 37;
constexpr uint8_t kTestApart = 0, kTestAttack = 2, kTestAttackToo = 3, kTestAttackLight = 11, kTestThrow = 4, kTestBody = 5, kTestThrown = 7, kTestGone = 0xFF;
// A sprite that looks left has its boxes turned round (a bit of a word, 32 bits)
constexpr uint32_t kFlags = 0x38, kTurned = 0x00080000u;
// The camera a sprite is put on the picture with (floats: where it looks, across and up, and from how far): 0x8C05C662
constexpr uint32_t kCameraAcross = 0x8C1850ECu, kCameraUp = 0x8C1850F0u, kCameraFar = 0x8C1850F4u, kCameraFlat = 0x8C185100u;
// ... and how far down from the middle of the picture its foot is (a float, below 0): less while the stage is drawn smaller
constexpr uint32_t kCameraFoot = 0x8C1850FCu;
constexpr uint32_t kFar = 0x48;

// --- the board's settings ---

// As the game keeps them while it runs (bytes), in the test menu's order: CONTINUE (0 on), LEVEL (kLevel), PLAY TIME
// (kPlayTime), VS CPU (the rounds each needs, by its place in the menu's own list), VS PLAY (1 to 5 rounds), VERSUS LIMIT (0 off, 5 to
// 20 wins), 1COIN VERSUS (0 off), and far after them VOICE (0 Japan, 1 English); and before them the language of the
// board's own settings (0 Japanese, 1 English), read again for each picture with words on it. Default: 0x8C03B5C8
constexpr uint32_t kSetLanguage = 0x8C2BA2EAu, kSetContinue = 0x8C2BA2EDu, kSetCpuRounds = 0x8C2BA2F0u, kSetRounds = 0x8C2BA2F1u;
constexpr uint32_t kSetVersusLimit = 0x8C2BA2F2u, kSetOneCoin = 0x8C2BA2F3u, kSetVoice = 0x8C2BA31Fu;

// How well the computer plays, looked up again each time it decides (0x8C062B70) by two things: the board's LEVEL as the game keeps
// it (a byte, 0 to 7), and how far into the game its opponent is (32 bits, the player's: 0 the first match to 8 the last, and 0
// between two players)
constexpr uint32_t kLevel = 0x8C2BA2EEu, kOpponent = 0x104, kOpponentLast = 8;

// The buttons (the JVS bits), as the cabinet's panel has them: weak, medium and strong slash over kick and special
constexpr uint16_t kA = 0x0200, kB = 0x0100, kC = 0x0080, kD = 0x0040, kE = 0x0020;
inline constexpr const char *kButtonNames[6] = {"A", "B", "C", "D", "E", ""};

// The model viewer's stage, as the random pick takes it (model.cpp's, read in game.cpp; 0: none)
inline int g_viewerStage = 0;

} // namespace naomicomp::samsptk

namespace naomicomp::model {
struct Description;
}
namespace naomicomp::samsptk {
const model::Description &Viewer(); // the model viewer's facts (model.cpp)
}
