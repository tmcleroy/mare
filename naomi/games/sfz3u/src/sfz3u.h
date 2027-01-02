// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Street Fighter Zero 3 Upper (set sfz3ugd): what is known of its RAM, with how it was found (games/sfz3u/PROGRESS.md).
// The game is Alpha 3's engine moved to the SH-4 (cps2recomp's games/sfa3, sfa3.h, the guide): the players' records
// have the same fields, in little-endian order, many at the same places and the rest moved by a fixed step; the steps'
// values are halved (an index where the 68000 kept a jump table's offset).
#pragma once

#include <cstdint>

namespace naomicomp::sfz3u {

// The credits shown (a byte): 0, 1, 2 with one and two coins in. Found from dumps at those three counts; set to 7, the
// title's CREDIT(S) showed 7
constexpr uint32_t kCredits = 0x0C4730C4;

// --- where the game is (bytes; RAM read every frame from the power on through a versus game's choices into a fight,
// and from a fight through a knock-out into the next round) ---

// The game's step: 1 at the choices (and in the attract's title), 2 from the match's first round on (Alpha 3's FF8004:
// 2 choosing, 4 the match); its sub-step (Alpha 3's FF8008, halved): 0-2 before the fight, 3 the rounds, 4 the match's
// end (whose own sub-steps reuse kRoundStep)
constexpr uint32_t kGameStep = 0x0C420162, kMatchStep = 0x0C420164;
constexpr uint8_t kGameChoosing = 1, kGameMatch = 2, kMatchRounds = 3;
// The round's step (Alpha 3's FF800C, halved): 0-2 its introduction (ROUND 1, FIGHT), 3 from the frame the players
// have their controls until the knock-out, 4-7 the round's end and the next one's setting up
constexpr uint32_t kRoundStep = 0x0C420166;
constexpr uint8_t kRoundFought = 3;
// Who is in (bit 0 player 1, bit 1 player 2): 1 after player 1's Start, 3 after player 2's
constexpr uint32_t kPlayersIn = 0x0C420195;
// The round's clock: seconds left (99 as a round begins) and the frames of the second (Alpha 3's FF8109 / FF810A, one
// byte after the other, as there); the round's result after it (1 player 1 won, 2 player 2: seen 1 after a knock-out)
constexpr uint32_t kClock = 0x0C420219, kClockFrames = 0x0C42021A, kRoundResult = 0x0C42021C;
constexpr uint8_t kClockFull = 99;
// The match's losers (a byte: bit 0 player 1, bit 1 player 2), set on the frame of the knock-out that ends the match and
// not on the ones before (RAM logged every frame of two-round matches: 2 the frame player 1's second knock-out of
// player 2 landed, 1 the frame player 2's of player 1 did; 0 through the rounds before), cleared before the next match
// is set up
constexpr uint32_t kMatchLosers = 0x0C42018A;

// The camera: the picture's left edge in the stage and its height, with the places the game keeps copies (found moving
// together in RAM dumps as the players walked to the right end: 448 as a round begins, 640 at the right end; the same
// layout as Alpha 3's FF8290, FF82A0, FF82A8). 256 to 640 across; the players stand from 280 to 1000 and begin a
// round at 544 and 736 (as Alpha 3's)
constexpr uint32_t kCameraX = 0x0C429036, kCameraY = 0x0C42903A;
inline constexpr uint32_t kCameraCopies[] = {0x0C429036, 0x0C429046, 0x0C42904E, 0x0C4291C6};
constexpr int kCameraLeft = 256, kCameraRight = 640;
constexpr int kStageLeft = 280, kStageRight = 1000;

// --- the players ---

// A player's record, player 2's right after player 1's (each record's +0x4C points at the other's)
constexpr uint32_t kPlayer1 = 0x0C4202E8, kPlayerSize = 0x45C;
inline uint32_t Player(int n) {
    return kPlayer1 + static_cast<uint32_t>(n) * kPlayerSize;
}
// Bytes of steps (Alpha 3's +05 and +06, halved): who is in charge of it (0 itself, 1 reeling from a hit or a guarded
// one, from the frame of contact until it can act) and what it does (0 standing, 1 crouching, 2 walking, 3 jumping,
// 5 attacking, 6 in its guarding pose); RAM read every frame of attacks hit and guarded
constexpr uint32_t kControl = 0x05, kAction = 0x06;
enum : uint8_t { kControlOwn = 0, kControlReeling = 1 };
enum : uint8_t { kActionStand = 0, kActionCrouch = 1, kActionWalk = 2, kActionJump = 3, kActionAttack = 5, kActionGuard = 6 };
constexpr uint32_t kFacesRight = 0x0B; // byte: not zero facing right (as Alpha 3's)
// Where it stands across the stage and its height (longs, 16 bits of fraction: the whole part is the high word),
// as Alpha 3's +10 and +14; height 40 on the floor
constexpr uint32_t kX = 0x12, kXFraction = 0x10, kY = 0x16;
constexpr int16_t kGround = 40;
constexpr uint32_t kFrame = 0x1C;    // long: the animation frame shown (10 bytes a frame here, the first its time)
constexpr uint32_t kOpponent = 0x4C; // long: the other player's record
// Health: what the player has (a hit takes it off at once) and what the bar shows (brought down after); full 0x90
// (Alpha 3's +50 / +52, 0x10 on)
constexpr uint32_t kHealth = 0x60, kHealthShown = 0x62;
constexpr uint16_t kHealthFull = 0x90;
constexpr uint32_t kGuarded = 0x65; // byte: FF when the last hit was guarded (Alpha 3's +55)
constexpr uint32_t kSide = 0x69;    // byte: which side it is on, a player's own things sharing it (Alpha 3's +59)
constexpr uint32_t kHitStop = 0x6F; // byte: frames it stands frozen while a hit lands (both players; Alpha 3's +5F)
// The tables of its boxes (longs: head, body, legs, push, eight bytes a box; attacks, 32 bytes each, the box first:
// Alpha 3's +90 to +A0, 0x30 on), and the current set of the four boxes it can be hit in and pushed by (a pointer to
// four bytes, each an index into its table)
constexpr uint32_t kBoxTables = 0xC0, kAttackTable = 0xD0, kBoxSet = 0xF0;
// What the animation frame does (a pointer to twelve bytes kept beside each frame: Alpha 3's frame bytes from +08 on;
// +0 the box set's number, +1 the attack's, 0 none): a standing HP's frames, the hit on the one with attack 3
constexpr uint32_t kFrameDoes = 0x118, kDoesAttack = 1;
// A box: words, its middle from where the object stands (across: as if facing left, turned about when facing right),
// half its width and height (as Alpha 3's)
constexpr uint32_t kBoxSize = 8, kAttackBoxSize = 0x20;
// What the attack's entry says of guarding it (Alpha 3's +15: a bit for each pose that cannot guard it, bit 0
// standing, 1 crouching, 2 in the air)
constexpr uint32_t kAttackUnguardable = 0x15;
constexpr uint32_t kCharacter = 0x142; // byte: who it is (Alpha 3's numbers: 0 Ryu, 1 Ken, 0x1C Vega; +0x102 there)
constexpr uint32_t kGauge = 0x15E;     // word: the super combo gauge, 0x90 full in every ism (poked: the bar followed)
constexpr uint16_t kGaugeFull = 0x90;
constexpr uint32_t kComputer = 0x165; // byte: 1 while the game plays this player (the arcade's opponent; Alpha 3's +125)
// Byte: the rounds this player has won in the match (0, 1, 2 in RAM dumps around each knock-out of a two-round match,
// player 1's and, in another match, player 2's; back to 0 as the next match is set up)
constexpr uint32_t kRoundsWon = 0x166;
// Byte: how well the computer plays this player, 0-31 (Alpha 3's +127, read by its chance tables and think times)
constexpr uint32_t kComputerLevel = 0x167;
constexpr uint32_t kIsm = 0x172;      // byte: the ism, signed: -1 X, 0 Z, 1 V (choices made up and down)
// The guard gauge (bytes): its size (60 in Z-ism, 76 X) and what guarding has taken of it (16 for a guarded HP, then a
// step back down every 30 frames or so). Alpha 3's +24C / +24D
constexpr uint32_t kGuardSize = 0x21C, kGuardTaken = 0x21D;
// The stun: the frames until it drains (180 after a hit), what has built up, how much stuns (40 at first: Alpha 3's)
// and set while stunned. Alpha 3's +2CB to +2CE, 0x20 back
constexpr uint32_t kStunTimer = 0x2AB, kStun = 0x2AC, kStunMost = 0x2AD, kStunned = 0x2AE;
// How a hit has it reel (Alpha 3's +54, 0x10 on, its values halved as the steps' are: 3 hit up into the air, 4 knocked down,
// its step +07 at 1 while it flies, 6 stunned)
constexpr uint32_t kReelKind = 0x64, kActionStep = 0x07;
constexpr uint8_t kReelJuggled = 3, kReelKnockedDown = 4;
// Who a player is by kCharacter, for the frame data log (Alpha 3's numbers; 0x12 and 0x14 are nobody there; 0x17 here has Ryu's name plate in a brown suit; 0x22 was seen too, not named)
inline constexpr const char *kCharacterNames[] = {
    "Ryu",   "Ken",   "Akuma",  "Charlie", "Chun-Li", "Adon",     "Sodom", "Guy",   "Birdie", "Rose",  "M. Bison",
    "Sagat", "Dan",   "Sakura", "Rolento", "Dhalsim", "Zangief",  "Gen",   "12",    "Gen",    "14",    "Balrog",
    "Cammy", "Ryu (17)",    "E. Honda", "Blanka", "R. Mika", "Cody",    "Vega",  "Karin", "Juli",   "Juni"};

// The choices: a byte a player, its bits set as each is made (4 on the character select, 1 the character, 2 the ism, 8
// the speed): 4 → 5 → 7 → 0x0F (RAM read every frame through a versus game's choices)
constexpr uint32_t kChoices = 0x3E;
constexpr uint8_t kChoosing = 0x04, kAllChosen = 0x0F;

// What the players throw: 24 records of 0x158 (Alpha 3's two pools of twelve), +00 1 for one in use, laid out as a
// player's for its place, its boxes and its side. Found from a RAM dump with Ryu's fireball out: its place moving
// across, and the free records around it each with +08 2
constexpr uint32_t kThrown = 0x0C421458, kThrownSize = 0x158;
constexpr int kThrownRecords = 24;

// The stage (bytes): the next match's (Alpha 3's FF8174), written as the choices end (seen: 0 on the frame after both
// players had chosen, Ryu against Ken) and copied the frame after to the match's own (Alpha 3's FF8100), which the
// fight is set up from. Held at a number from the choices into the fight, the fight was on that stage: each of 0 to
// 0x47 tried so, a still of each fight's start. The numbers are Alpha 3's up to 0x1C where it has a stage (Sagat's
// 0x0B, Vega's 0x1C...), with Upper's own after them; 0x12-0x14, 0x1F, 0x2A and 0x37-0x42 gave Ryu's again, and
// 0x2B-0x36 and 0x43 on left the board on the loading screen
constexpr uint32_t kStageNext = 0x0C420274, kStage = 0x0C420210;
inline constexpr uint8_t kStageNumbers[] = {0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C,
                                            0x0D, 0x0E, 0x0F, 0x10, 0x11, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1A, 0x1B, 0x1C,
                                            0x1D, 0x1E, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x28, 0x29};
inline constexpr const char *kStageNames[] = {
    "Ryu's (the castle at sunset)", "Ken's (the resort)",          "Akuma's (the cave)",            "Charlie's (the hangar)",
    "Chun-Li's (the parade)",       "Adon's (the temple ruins)",   "Sodom's (the street at night)", "Guy's (the arches)",
    "Birdie's (the rail yard)",     "Rose's (the stairway)",       "The final stage (the skulls)",  "Sagat's (the reclining Buddha)",
    "Dan's (the playground)",       "Sakura's (the shopping street)", "Rolento's (the tank depot)", "Dhalsim's (the temple)",
    "Zangief's (the furnace)",      "Gen's (the harbour)",         "Balrog's (the casino)",         "Cammy's (the windmills)",
    "The cave at night",            "E. Honda's (the bath house)", "Blanka's (the jungle river)",   "R. Mika's (the wrestling show)",
    "Cody's (the jail)",            "Vega's (the cage)",           "The ship's deck at night",      "The rainy garden",
    "The train in the mountains",   "The square with the spears",  "The club at sunset",            "The desert arch",
    "The cave in red",              "The stones under the clouds", "The stones at night",           "The stones in green",
    "The stones in red",            "The shopping street at night"};
static_assert(sizeof(kStageNumbers) == sizeof(kStageNames) / sizeof(kStageNames[0]));

// The game's short names for the six buttons, in JVS order (game.cfg's buttons)
inline constexpr const char *kButtonNames[6] = {"LP", "MP", "HP", "LK", "MK", "HK"};

} // namespace naomicomp::sfz3u

namespace naomicomp::colours {
struct Description;
}
namespace naomicomp::model {
struct Description;
}
namespace naomicomp::sfz3u {
const model::Description &Viewer();     // the model viewer's facts (model.cpp)
const colours::Description &Colours();  // the colour editor's facts (model.cpp)
}
