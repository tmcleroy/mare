// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Guilty Gear XX Accent Core (set ggxxac): what is known of its RAM and code, with how it was found
// (games/ggxxac/PROGRESS.md). It is Guilty Gear XX's engine built again, so most of this was found from XX's
// (games/ggxx/src/ggxx.h): a routine of XX's found here by its instruction words (literal loads' and branches'
// displacements left out), and a global of XX's by the code that loads its address, matched the same way, the
// literal read at the same place here. Each was then checked in a running game as said. The names are ggxx.h's, so
// the features' one source (games/ggxx/src/engine.h) builds for either.
#pragma once

#include <array>
#include <cstdint>
#include <utility>

namespace naomicomp::ggxxac {

// The board's first start. This version asks nothing: its start-up (0x0C0299E4) makes the same two checks as XX's
// (the settings in the EEPROM 0x0C029AFA, the records in the backup RAM 0x0C02A270: XX's routines, found by their
// words) and where either fails writes its defaults at once (0x0C029AB0, 0x0C02A218) with no screen and no wait. A
// new board run with no presses goes straight to the logos
struct Prompt {
    uint32_t checked, over, code;
};
inline constexpr std::array<Prompt, 0> kPrompts = {};

// The credits (one byte): XX's 0x0C16ED80 has no code that loads its address; its neighbours 0x0C16EE4C and
// 0x0C16EE78 are 0x6D750 further on here, and so is this. 0 → 1 → 2 with the two coins, 1 after player 1's Start, 0
// after player 2's; kept at 9 by free play the screen shows CREDIT(S) 9 and Start begins a game with no coin
constexpr uint32_t kCredits = 0x0C1DC4D0;

// The stage's pieces: XX's routine word for word (ggxx.h has what it does), with its camera here. The 640.0 it tests
// the left edge against is at kStagePieceRight
constexpr uint32_t kStagePieceSeen = 0x0C04612E, kStagePieceSeenTail = 0x0C046140, kStagePieceRight = 0x0C0461C0;
constexpr uint32_t kStagePieceSeenTailCode = 0x892D2008u;
constexpr uint32_t kStageCamera = 0x0C1D446C; // (x, y, zoom: -320, -440 and 1 as a round begins)
// Who plays each side (a byte each): 1, 1 at the title; 0, 1 once player 1 is in; 0, 0 with player 2 (a two-player
// run's RAM at each step). XX's are two bytes after its "chosen" bytes; here four
constexpr uint32_t kSideVacant = 0x0C1CED8E;
// Each side's character once chosen (a byte each; from XX's 0x0C160D8E by the code that loads it), and the
// characters (16 bits each, from XX's 0x0C160D48: Sol 1, Ky 2, Dizzy 16)
constexpr uint32_t kSideChosen = 0x0C1CED8A;
constexpr uint32_t kCharacters = 0x0C1CED48;
// The select screen's countdown in seconds. Not a global here: the select screen has memory of its own (the game's
// heap), whose address is at kSelectWork from the first select screen on (0 before); the countdown is 32 bits at +12
// of it (30 as the screen opens, 26 with 26 on the screen, 0 once both have chosen), +4 is 2 while the screen is up.
// Found from the number on the screen, the pointer by looking for what points at it (another, 0x0C1D64F8, is set
// only when the title has been shown: not in a training session's start)
constexpr uint32_t kSelectWork = 0x0C181FF4, kSelectClock = 12;
constexpr uint8_t kSelectClockFull = 30;
// The round's phase (a byte; from XX's 0x0C15D2FC, 33 of its loads agreeing): 0 outside a round, 1 through the
// introduction (DUEL 1, LET'S ROCK), 2 from the frame the clock starts
constexpr uint32_t kRoundPhase = 0x0C1CC984;
constexpr uint8_t kPhaseFought = 2;
// The round's clock in frames (16 bits; from XX's 0x0C15E610): 5940 through the introduction, one less a frame after
constexpr uint32_t kClock = 0x0C1CD364;
constexpr uint16_t kClockFull = 99 * 60;

// Each side's record. A character's object points at it (+0x20: 0x0C1D476C and 0x0C1D4894), and as in XX what is
// used starts 0x3C in; the records are 0x128 bytes here (XX 0xD4), with 0x14 more bytes before the tension than XX
// has. Each field seen while player 1 walked up to player 2 and hit it with Heavy slash:
constexpr uint32_t kRecordP1 = 0x0C1D47A8;
constexpr uint32_t kRecordStride = 0x128;
// The computer plays a side whose record byte +0x2D is set (as in XX: 2 in a game against the computer, 0 for a
// player); set on player 2 in a training fight, the computer played it
constexpr uint32_t kComputerPlays = 0x2D;
constexpr uint8_t kComputerPlaysAgainst = 2;
constexpr uint32_t kHealth = 0x14;      // 16 bits: 420 full (379 after Sol's Heavy slash); the bar's own value at +0x16
constexpr uint16_t kHealthFull = 420;
constexpr uint32_t kTension = 0x94;     // 32 bits: 0 to 10000 (walking forward 420 → 504, the hit 504 → 888)
constexpr uint32_t kTensionFull = 10000;
constexpr uint32_t kHitCount = 0x9E;    // 16 bits: frames this side has been in the combo it is taking
constexpr uint32_t kBeingHit = 0xA6;    // 16 bits: 1 from a hit until the side is out of hit stun (or up again)
// Each side's character object: player 1's where XX's is, player 2's 0x118 after it (XX 0x100); the fields used are
// where XX has them (+4 of a side's record is the other side's object)
constexpr uint32_t kObjectP1 = 0x0D688028;
constexpr uint32_t kObjectStride = 0x118;
constexpr uint32_t kPosX = 0xA0;        // 32 bits, a hundredth of a pixel: -14400 and 14400 as a round begins
// (both walked left as far as they go: player 1 stops at -74000, the camera's middle at -44000 with the view 64000
// wide, so the stage ends at 76000; XX's is narrower. Seen on one stage)
constexpr int32_t kCorner = 72000, kCornerApart = 16000;
// The camera (XX's structure, from its 0x0C165FE4 on): the view's middle, kept twice (XX's third copy, +0x68, is
// something else here), its left edge, and the two characters' positions as the camera last saw them
constexpr uint32_t kCameraMiddle[2] = {0x0C1D45D4, 0x0C1D45E4};
constexpr uint32_t kCameraLeft = 0x0C1D462C;
constexpr uint32_t kCameraFollows = 0x0C1D4610;
constexpr int32_t kStageEdge = 76000, kViewWidth = 64000;
constexpr uint32_t kPosY = 0xA4;        // 32 bits: 0 on the ground, negative above it
// The object's state (16 bits at +0x0C) and flags (+0x2C), as XX's where the same things were done (Sol against Sol):
// 0 standing, 1 crouching, 4 before a jump, 5 and 6 walking, 7 and 8 a jump, 21 landing, 25 Kick, 28 Heavy slash, 35
// an attack in the air; 53 and 57 a guard held with an attack near, 54 and 58 guard stun (standing, crouching); the
// flags 0xC05F through an attack and stun. The hit states are numbered differently (39 hit standing, 45 crouching,
// 49 in the air, then 51, 76, 50 and 23 down and up again; XX 37 and 43): nothing here uses them
constexpr uint32_t kState = 0x0C;
constexpr uint16_t kStateGuardStand = 54, kStateGuardCrouch = 58;
// (both jumping, player 1's air Slash against player 2 holding back: 60 through the guard's stun, as XX)
constexpr uint16_t kStateGuardAir = 60, kStateHitAir = 49;
constexpr uint32_t kFlags = 0x2C;
constexpr uint16_t kFlagsLocked = 0xC000, kFlagsLockedMask = 0xFF00;

// A character's boxes this frame: XX's list (ggxx.h), read by the same hit test (here 0x0C04F31C: its walker
// 0x0C04EC12, the overlap 0x0C04F134). Checked by the boxes drawn over the characters
constexpr uint32_t kBoxList = 0x48, kBoxCount = 0x74, kBoxSize = 12, kMirrored = 0x02;
// The other objects the hit test goes through (what the characters throw), as XX's (ggxx.h): 32 of the same size and
// layout in the array named by the pointer after the characters' (0x0C1D2EB8 points at kObjectP1, as XX's 0x0C1648FC
// does; the next word at the array, 8 bytes past the two characters, as XX's). The extra box, the scale and the live
// bit are taken to be where XX has them (the box list and count are)
constexpr uint32_t kBoxExtra = 0x4C, kBoxScaleX = 0x44, kBoxScaleY = 0x46;
constexpr uint32_t kOtherObjects = 0x0C1D2EBC, kOtherObjectCount = 32, kObjectFlags = 0x04, kObjectLive = 1;
constexpr uint32_t kBoxAttack = 1, kBoxHurt = 2;

// --- the model viewer (games/ggxx/src/viewer.h; ggxx.h says more of each) ---
// The select screen's records are in its own memory (kSelectWork has the address): player 1's 0x18C bytes in, then
// player 2's, 0x98 each; +32 (a long) the character under the cursor, its number less 1, read each frame from where the
// cursor is (+0, +4, floats), so the viewer moves the cursor. Found from XX's by a write
// watch on kCharacters (written by 0x0C0BA786, called from 0x0C0CA248, which reads the record), then each number
// written there before the button and the round looked at
constexpr uint32_t kSelectRecordWork = kSelectWork, kSelectRecord = 0x18C, kSelectRecordSize = 0x98, kSelectRecordCharacter = 32;
constexpr uint32_t kSelectRecordBias = 1;
// The middle of each character's hexagon, from the select screen's own map of who is where (0x0C0CAE4A looks the cursor
// up in a 608 x 212 map of numbers, the one the pointer at the work's +24, plus 0x128, gives; 255 is RANDOM)
inline constexpr std::pair<float, float> kSelectCursor[] = {
    {280, 296}, {358, 296}, {409, 322}, {254, 373}, {51, 349},  {511, 374}, {127, 374}, {384, 373},
    {460, 348}, {536, 323}, {485, 297}, {77, 272},  {178, 348}, {229, 322}, {435, 399}, {153, 297},
    {203, 399}, {587, 349}, {102, 323}, {561, 272}, {434, 271}, {204, 271}, {319, 345}};
// Scripts as XX's, at the same places in the object; the interpreter is 0x0C063760, its table of lengths here. It has a
// second instruction that shows a sprite and waits, 97, twelve bytes long
constexpr uint32_t kActions = 0xD0;
constexpr uint32_t kSprite = 0x34;
constexpr uint32_t kScript = 0xE0;
constexpr uint32_t kScriptElapsed = 0xEA;
constexpr uint32_t kOpcodes = 0x0C11CB20;
constexpr uint8_t kOpFrameToo = 97;
constexpr uint32_t kViewerScript = 0x0C001000;
// The camera's flags (XX's: 0x38 past the first of the copies of the view's middle, as there)
constexpr uint32_t kCameraFlags = 0x0C1D460C;
// Depths (1/z) as XX's; here the tension and character gauges are at 57 to 70 and the back of Order-Sol's own gauge at 85
// (seen on his stage), and no faces are drawn from the fighters' sprites
constexpr float kDepthPlayer = 180.0f, kDepthShadow = 190.0f;
inline constexpr std::pair<float, float> kDepthsHud[] = {{0, 5}, {48, 71}, {84, 86}, {249, 291}};
constexpr float kFaceRight = 0, kFaceBottom = 0; // (none)

// --- the colour editor (games/ggxx/src/viewer.h) ---
// Each side's loaded palette pointer table (P1 at +0, P2 at +4): entry[set] points to a 0x20C-byte block whose 256
// ARGB1555 colors begin at +12. Color index per side (0..4 P/K/S/HS/D, 5..9 Start+P/K/S/HS/D) is at kColourIndex.
constexpr uint32_t kPaletteTables = 0x0C1D260C;
constexpr uint32_t kColourIndex = 0x0C1CED8A;
inline constexpr const char *kColourSetNames[] = {"P", "K", "S", "HS", "D", "Start+P", "Start+K", "Start+S", "Start+HS", "Start+D"};
constexpr int kColourSets = static_cast<int>(std::size(kColourSetNames));

// The twenty-three, in the game's numbering (the number 1 is Sol; 21 to 23 are new here)
inline constexpr const char *kCharacterNames[] = {
    "Sol",   "Ky",        "May",  "Millia", "Axl",    "Potemkin", "Chipp",     "Eddie",  "Baiken", "Faust",  "Testament", "Jam",
    "Anji",  "Johnny",    "Venom", "Dizzy", "Slayer", "I-No",     "Zappa",     "Bridget", "Robo-Ky", "A.B.A", "Order-Sol"};
// The stages: whose each is (that character as player 2 brings it), from a fight against each of the twenty-three
struct Stage {
    uint8_t opponent;
    const char *name;
};
inline constexpr Stage kStages[] = {
    {1, "Sol and Ky's (the cathedral)"},       {3, "May and Johnny's (the airship)"},
    {4, "Millia and Axl's (the riverside)"},   {6, "Potemkin and Robo-Ky's (the works)"},
    {7, "Chipp and Bridget's (the forest)"},   {8, "Eddie and Venom's (the red sea)"},
    {9, "Baiken and Anji's (the shrine)"},     {10, "Faust and Zappa's (the broken angel)"},
    {11, "Testament and Dizzy's (the ruins)"}, {12, "Jam's (the town at sunset)"},
    {17, "Slayer's (the stone king)"},         {18, "I-No's (the tower)"},
    {22, "A.B.A's (the candlelit hall)"},      {23, "Order-Sol's (the grey ruin)"}};

// The game's short names for the six buttons, in JVS order (game.cfg's buttons): as XX's, each seen in a fight
inline constexpr const char *kButtonNames[6] = {"K", "S", "HS", "P", "D", "6"};

} // namespace naomicomp::ggxxac
