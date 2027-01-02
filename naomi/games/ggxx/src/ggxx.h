// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Guilty Gear XX (set ggxx): what is known of its RAM and code, with how it was found (games/ggxx/PROGRESS.md)
#pragma once

#include <array>
#include <cstdint>
#include <utility>

namespace naomicomp::ggxx {

// The board's first start. The game's start-up (around 0x0C0219C0) checks its settings in the I/O board's EEPROM
// (0x0C021BAA) and its records in the backup RAM (0x0C022104); where either is not its own (a new board: the check
// returns other than 0) it shows "EEPROM ID or Version Err" / "BACKUPRAM ID Err ... Press Start Button key To Start
// Default Setting" and waits for either player's Start, then writes its defaults. For each: where the check returns
// to, where the wait ends, and the code's first two words where it returns (found from the messages' text in RAM and
// the code that names it)
constexpr uint32_t kSettingsChecked = 0x0C0219EA, kSettingsPromptOver = 0x0C021A58, kSettingsCheckedCode = 0x89362008u;
constexpr uint32_t kRecordsChecked = 0x0C021A8E, kRecordsPromptOver = 0x0C021B3C, kRecordsCheckedCode = 0x895E2008u;
struct Prompt {
    uint32_t checked, over, code;
};
inline constexpr std::array<Prompt, 2> kPrompts = {{{kSettingsChecked, kSettingsPromptOver, kSettingsCheckedCode},
                                                    {kRecordsChecked, kRecordsPromptOver, kRecordsCheckedCode}}};

// The credits (one byte): 0 → 1 → 2 with each coin. RAM compared around two coins and a Start gave four bytes that
// count so (0x0C15D1A8, 0x0C16ED80, 0x0C16EE4C, 0x0C16EE78); poking each told them apart: with this one set the others
// follow, the screen shows it, and Start begins a game
constexpr uint32_t kCredits = 0x0C16ED80;

// The stage's pieces (the background is a picture cut into textured pieces, each with its place in the world: x a
// float at +20, its width a word through the pointer at +56). The routine at 0x0C03A78A asks whether a piece is on the
// screen: the vertical test first (0x0C03A6F4, which returns here), then its left and right edges on the screen from the
// camera (x a float at kStageCamera, the zoom at +8), left out when the left edge is past 640 (the float at
// kStagePieceRight) or the right edge before 0. Found by forcing the wide picture on in a fight and setting each 640.0
// in the code to 747.0 in turn: this one filled the right margin
constexpr uint32_t kStagePieceSeen = 0x0C03A78A, kStagePieceSeenTail = 0x0C03A79C, kStagePieceRight = 0x0C03A900;
constexpr uint32_t kStagePieceSeenTailCode = 0x892D2008u; // (the code's first two words where the vertical test returns)
constexpr uint32_t kStageCamera = 0x0C1657D4;
// Who plays each side (a byte each, player 1's then player 2's): 1 while the side is nobody's or the computer's, 0
// once that player is in. RAM compared over a two-player run (title, player 1 in, player 2 in) and a game against the
// computer (player 2's stays 1 through the fight)
constexpr uint32_t kSideVacant = 0x0C160D92;
// Each side's character once chosen on the select screen (a byte each: 0 until that player's button, then 1 through
// the match), and the characters themselves (16 bits each at 0x0C160D48: Sol 1, Ky 2, May 3)
constexpr uint32_t kSideChosen = 0x0C160D8E;
constexpr uint32_t kCharacters = 0x0C160D48;
// The select screen's countdown in seconds (a byte): 30 as the screen opens, 0 before any select screen (it keeps its
// last value afterwards). Found from the numbers on screen at three frames
constexpr uint32_t kSelectClock = 0x0C167ED4;
constexpr uint32_t kSelectWork = 0; // (the countdown is a global here; Accent Core keeps it in the select screen's memory)
constexpr uint8_t kSelectClockFull = 30;
// The round's phase (a byte): 0 outside a round, 1 its introduction, 2 from the frame the players have their controls
// (the clock starts then). Found as the only global that changes on that frame
constexpr uint32_t kRoundPhase = 0x0C15D2FC;
constexpr uint8_t kPhaseFought = 2;
// The round's clock in frames (16 bits): 5940 (99 x 60) as the round begins, one less a frame; the screen shows it
// in sixtieths
constexpr uint32_t kClock = 0x0C15E610;
constexpr uint16_t kClockFull = 99 * 60;

// Each side's record (0xD4 bytes; player 1's, then player 2's), from RAM compared while player 2 was hit and player 1
// walked and attacked:
constexpr uint32_t kRecordP1 = 0x0C1661B0;
constexpr uint32_t kRecordStride = 0xD4;
// The computer plays a side whose record byte +0x2D is set (2 in a game against the computer; 0 for a player): the
// computer's routines run for it from the next frame. Found comparing player 2's record in a game
// against the computer and in a training session; set on player 2 in a training fight, the computer played it
constexpr uint32_t kComputerPlays = 0x2D;
constexpr uint8_t kComputerPlaysAgainst = 2;
constexpr uint32_t kHealth = 0x14;      // 16 bits: 420 full; the bar's own value follows at +0x16 and a copy at +0x74
constexpr uint16_t kHealthFull = 420;
constexpr uint32_t kTension = 0x80;     // 32 bits: 0 to 10000 (walking forward and attacking add to it)
constexpr uint32_t kTensionFull = 10000;
constexpr uint32_t kHitCount = 0x8A;    // 16 bits: frames this side has been in the combo it is taking
constexpr uint32_t kBeingHit = 0x92;    // 16 bits: 1 from a hit until the side is out of hit stun
// Each side's character object (0x100 bytes; player 1's at 0x0D688028, player 2's after it):
constexpr uint32_t kObjectP1 = 0x0D688028;
constexpr uint32_t kObjectStride = 0x100;
constexpr uint32_t kPosX = 0xA0;        // 32 bits, a hundredth of a pixel: -14400 and 14400 as a round begins
// (player 1 walked back from the round's start stops at -62199 on the castle stage: the wall. Start over's corners put
// the nearer character a little inside it)
constexpr int32_t kCorner = 60000, kCornerApart = 16000;
// The camera (32 bits each, the same units): the view's middle, kept three times (0 as a round begins, -23899 with
// player 1 at the left wall, where the view is 80000 wide: it widens as the characters part), and its left edge (-32000
// in the middle). The game keeps both characters within 31800 of the middle, so Start over's corners move it too
constexpr uint32_t kCameraMiddle[3] = {0x0C165FE4, 0x0C165FF4, 0x0C16604C};
constexpr uint32_t kCameraLeft = 0x0C16603C;
constexpr uint32_t kCameraFollows = 0x0C166020; // the two characters' positions as the camera last saw them
constexpr int32_t kStageEdge = 63900, kViewWidth = 64000;
constexpr uint32_t kPosY = 0xA4;        // 32 bits: 0 on the ground, negative above it
// The object's state (16 bits at +0x0C), the same numbers for Sol and Ky: 0 standing, 1 crouching, 2 and 3 going down
// and up, 4 before a jump, 5 and 6 walking, 7 and 8 a jump's rise and fall, 21 landing, 24-30 seen for normal attacks,
// 37 hit standing, 43 hit crouching, 53 and 57 a guard held with an attack near (standing, crouching), 54 and 58 guard
// stun. And its flags (16 bits at +0x2C): 0xC05F through an attack, hit stun and guard stun (nothing can be done),
// 0x01xx standing, crouching and walking, 0xC53F in a jump
constexpr uint32_t kState = 0x0C;
constexpr uint16_t kStateGuardStand = 54, kStateGuardCrouch = 58;
// In the air (both jumping, player 1's air Slash, state 35, against player 2 holding back): 60 a guard's stun, the
// flags 0xC05F as on the ground; 49 hit in the air (a ground attack cannot be guarded in the air: Sol's standing
// Heavy slash hit a jumping Ky holding back)
constexpr uint16_t kStateGuardAir = 60, kStateHitAir = 49;
constexpr uint32_t kFlags = 0x2C;
constexpr uint16_t kFlagsLocked = 0xC000, kFlagsLockedMask = 0xFF00;

// A character's boxes this frame: the object's list (a pointer at +0x48, a count byte at +0x74, 12 bytes a box: x, y
// signed 16 bits from the character's place, in pixels of the board's 640 x 480 picture, y up negative; width, height;
// and its kind, 32 bits: 1 an attack box, 2 a hurt box, 0 counted with the hurt boxes, 3 to 6 neither). The object's
// byte +2 is 1 when the boxes are mirrored (x becomes -x - width: the character faces right). Read from the game's
// hit test (0x0C044C00 on: the list's walker 0x0C0444FC, a box made a rectangle 0x0C04420C, the overlap 0x0C044A18),
// found from the write that names the attacker in the object that is hit (0x0C0446FA). An attack's boxes are in the
// list only on the frames it can hit (Sol's Heavy slash: three of kind 1 from its 9th frame). The object's words at
// +0x44 and +0x46 scale the boxes (a thousandth each) when above 0; they were -1 (no scaling) in all that was seen
constexpr uint32_t kBoxList = 0x48, kBoxCount = 0x74, kBoxSize = 12, kMirrored = 0x02;
// More of it, read from the same routines. The walker takes one more box after the list's when the object's +0x4C is
// not 0 (a pointer to it). The rectangle's maker scales by +0x44 across and +0x46 down (+0x46 not above 0: by +0x44
// both ways). The hit test takes its objects from 0x0C044414: the two characters (the array a pointer at 0x0C1648FC
// names, kObjectP1), then 32 more objects of the same 0x100 bytes and layout in the array the pointer at 0x0C164900
// names, each only while bit 0 of its +0x04 (32 bits) is set. What a character throws is one of those: Ky's Stun
// Edge was the first of them in RAM dumps (its +0x44 2000 as it forms, then 1000, one attack box in its list from the
// frame it flies, the rest kinds 3 and 5), as were the hit sparks (kind 3 only)
constexpr uint32_t kBoxExtra = 0x4C, kBoxScaleX = 0x44, kBoxScaleY = 0x46;
constexpr uint32_t kOtherObjects = 0x0C164900, kOtherObjectCount = 32, kObjectFlags = 0x04, kObjectLive = 1;
constexpr uint32_t kBoxAttack = 1, kBoxHurt = 2;
// On the screen: the stage camera's floats (kStageCamera: x, y, zoom; -320, -440 and 1 as a round begins) place a
// point of the world, in pixels, at (world - camera) x zoom; a character's place is its kPosX and kPosY over 100

// The stage. No stage of its own was found in the game's globals: across fights against Ky (the castle), May (her
// ship) and Slayer (his stage) the only words that follow the stage are player 2's character (kCharacters + 2) and
// the file loader's records of it, so a fight is on player 2's character's stage. Setting that word after the choice
// (three windows tried between the pick and the fight) leaves a black screen: the characters' files are asked for by
// it too (the loader 0x0C0397DC is given 4 x character - 3 and 4 x character). 0x0C0386D2, which the set-up hands each
// side's character to (0x0C0473C0), makes the characters' objects, not the stage. So there is no Stage row: the
// stage is chosen by choosing player 2's character

// --- the model viewer (viewer.h) ---
// The select screen's record of each side (player 1's, then player 2's): +20 where its cursor is on the wheel, +32
// (a long) the character under it, which is what is chosen when the button comes: the game copies it to kCharacters
// once both have chosen (0x0C08FCB4, found by a write watch; its caller 0x0C089588 reads this record). Written there
// before the button, any of the characters is chosen (each of 1 to 20 tried: the round loaded with that name on the
// bar; 21 to 24 left the board on the VERSUS screen). The stage is player 2's character's (above)
constexpr uint32_t kSelectRecord = 0x0C16801C, kSelectRecordSize = 60, kSelectRecordCharacter = 32;
constexpr uint32_t kSelectRecordWork = 0, kSelectRecordBias = 0; // (the records are globals; +32 is the number itself)
inline constexpr std::pair<float, float> kSelectCursor[] = {{0, 0}}; // (no free cursor: the number is written)
// An object's action (its animation): a script of instructions, the first byte of each its kind. 0 shows a frame:
// +1 the frames of the game it is shown for, +2 (16 bits) the sprite; 0xFF ends the script; any other does something
// (sounds, movement, effects) and is as many bytes long as the second long of its entry in the table at kOpcodes
// (8 bytes an entry) says. A script is 8 bytes of header, then its instructions. The interpreter is 0x0C05492E, the
// routine that starts an action 0x0C054C42 (both found by write watches on the object's script fields)
constexpr uint32_t kActions = 0xD0;       // long: the character's table of scripts, by action number (233 Axl, 214 Baiken)
constexpr uint32_t kSprite = 0x34;        // 16 bits: the sprite the interpreter took from the last such instruction
constexpr uint32_t kScript = 0xE0;        // long: the next instruction
constexpr uint32_t kScriptElapsed = 0xEA; // 16 bits: frames the sprite has been shown; at kScriptElapsed + 2 its time
constexpr uint32_t kOpcodes = 0x0C0E4EF8;
constexpr uint8_t kOpFrameToo = 0; // (no second kind of instruction that shows a sprite)
// (16 bytes of RAM nothing uses: zero in every dump, below where the game is loaded; the viewer's own script)
constexpr uint32_t kViewerScript = 0x0C001000;
// The camera's flags, read from the routine that follows the players (0x0C0421BC): bit 0, it follows player 1 only
// (bit 1 player 2 only); bit 2, the distance between the two is taken as none (it zooms out by it, up and down too);
// 0x100 and 0x200 leave a player's last place
constexpr uint32_t kCameraFlags = 0x0C16601C;
// What is drawn at which depth (1/z), seen in the scenes of four fights: player 1's sprite at 180 (player 2's at
// 187), its shadow at 190 (197), its face by the bar at 181; effects up to 222; the HUD's words at 2 and 3 (DANGER 49), the tension
// gauges at 50 and 60, Johnny's coins from 61 to 65, the bars and clock from 250 to 290; the stage behind 300, what it has in front of the fighters at
// 10, 30, 100, 110 and 120 (the works' block, the forest's grass, the ruins' rock and light: seen by comparing the
// viewer's picture with the game's own of the same state on all 14 stages)
constexpr float kDepthPlayer = 180.0f, kDepthShadow = 190.0f;
inline constexpr std::pair<float, float> kDepthsHud[] = {{0, 5}, {48, 66}, {249, 291}};
// The face by player 1's bar is its sprite again, small, and in some of the actions at the fighter's own depth: told by
// where it is (this corner of the picture, right and bottom edges)
constexpr float kFaceRight = 64, kFaceBottom = 92;

// --- the colour editor (games/ggxx/src/viewer.h) ---
// Character-indexed array of palette pointer tables (entry[set] + 12 = 256 ARGB1555 colors).
// Color index per side: 0=P, 1=K, 2=S, 3=HS, 4=Start, 5=D.
constexpr uint32_t kPaletteTables = 0x0C1640C0;
constexpr uint32_t kColourIndex = 0x0C160D8E;
inline constexpr const char *kColourSetNames[] = {"P", "K", "S", "HS", "Start", "D"};
constexpr int kColourSets = static_cast<int>(std::size(kColourSetNames));

// The characters, by their numbers in the game from 1 (the name each showed on the bar)
inline constexpr const char *kCharacterNames[] = {"Sol",    "Ky",        "May",    "Millia", "Axl",   "Potemkin", "Chipp",
                                                  "Eddie",  "Baiken",    "Faust",  "Testament", "Jam", "Anji",     "Johnny",
                                                  "Venom",  "Dizzy",     "Slayer", "I-No",   "Zappa", "Bridget"};
// The stages: whose each is (that character as player 2 brings it), from a fight against each of the twenty
struct Stage {
    uint8_t opponent;
    const char *name;
};
inline constexpr Stage kStages[] = {{1, "Sol and Ky's (the cathedral)"},
                                    {3, "May and Johnny's (the airship)"},
                                    {4, "Millia's (the fountain)"},
                                    {5, "Axl's (the rainy street)"},
                                    {6, "Potemkin and Faust's (the works)"},
                                    {9, "Chipp, Baiken and Anji's (the shrine)"},
                                    {8, "Eddie's (the great skull)"},
                                    {11, "Testament's (the ruins at night)"},
                                    {12, "Jam's (the noodle stall)"},
                                    {15, "Venom's (the chained statue)"},
                                    {16, "Dizzy and Bridget's (the forest)"},
                                    {17, "Slayer's (the stone king)"},
                                    {18, "I-No's (the clock tower)"},
                                    {19, "Zappa's (the crystal town)"}};

// The game's short names for the six buttons, in JVS order (game.cfg's buttons)
inline constexpr const char *kButtonNames[6] = {"K", "S", "HS", "P", "D", "6"};

} // namespace naomicomp::ggxx
