// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Capcom vs. SNK 2 (set cvs2): what is known of its RAM, with how it was found (games/cvs2/PROGRESS.md)
//
// Names: the decompilation of this program (gibletto/cvs2-naomi-dc, its US build; tools/symbols.sh, tools/sym.py) names
// the game's structures, and each fact below gives its name in brackets. A side's record is its fighter's work
// (PLAYER_WORK: player_work at 0x0C241860, player 2's kSideStride on); the match record is the system work (SYSTEM_WORK,
// Sys); thrown things are works of the same layout on a list (Hitck_chain_top); the fight's camera is cam_w[0]. Many of
// these were found in RAM first and only named later; where the name showed a guess wrong, the fact says so. Names
// only: the code here is our own (docs/READABLE.md)
#pragma once

#include <cstdint>
#include <utility>

namespace naomicomp::cvs2 {

// The credits (one byte): 0 → 1 → 2 → 3 with coins, 3 → 1 when a game starts (the board's setting asks two per
// game). RAM compared around three coins and a start; poking candidates told it apart (the screen showed this one)
constexpr uint32_t kCredits = 0x0C2945AC;

// Each side's health (16 bits): now, as the bar shows it, and the most (which depends on the character's ratio).
// Player 1's at 0x0C2419A8, player 2's 0x5CC later. Found from RAM read every 10 frames while player 1 was combo'd:
// it fell in steps of 900-1100 with the bar (11520 → 5300). (PLAYER_WORK's damage_new, damage_old, damage_max: its
// work + 0x148)
constexpr uint32_t kHealthP1 = 0x0C2419A8;
constexpr uint32_t kSideStride = 0x5CC;
constexpr uint32_t kHealthNow = 0, kHealthShown = 2, kHealthMost = 4;
// In the same record, from the health (RAM read every frame around a hit, and before and after the sides crossed):
// (each named from the record's start, health - 0x148)
constexpr uint32_t kComboHits = 0x40; // byte: 1 from the hit until the character can act again (30 frames for a heavy); the
                                      // hits of the combo it is taking (dm_dm_cnt)
constexpr uint32_t kHitFreeze = 0x09; // byte: counts down the hit's freeze (14 frames for a heavy) (hs_timer)
constexpr uint32_t kFacing = 0x72;    // byte: 1 while the other side is to its right (pl_chr_dir)
// The character's state (record +0x006 = health - 0x142): 0 free, 1 hit or guard stun (a guarded attack's too, after
// its freeze, through which it is 0; the first frame out of 1 is the first the side can act), 5 in an attack, 6
// guarding (also before contact, for proximity guard). The attacker's contact flag (health - 0x96, record +0xB2: 255 from the
// frame an attack connects, hit or guarded). Read every frame of a hit and a block with the defender mashing: Ryu's
// close LP starts, connects the next frame; guarded, Kyo acts 5 frames after contact. (The state is routine_2, one of
// the work's four nested steps, routine_0 to routine_3 at +4; the contact flag is cg_type, the code the animation's
// frame hands the program: its frames after contact carry 255)
// The state counts for a character that acts: the step before it, routine_1 (+0x005), is 0 then, 1 held in hit or guard
// stun, when the state is a step of that (hit_check_sub reads both). So state 1 with routine_1 0 is the character going down
// into a crouch or getting up from one, and state 7 a special or a super, 10 a roll or a dodge (each seen in RAM read every frame)
constexpr uint32_t kActs = 0x005;
constexpr uint8_t kActsFree = 0, kActsHeld = 1;
constexpr int32_t kState = -0x142;
constexpr int32_t kContact = -0x96;
constexpr uint8_t kStateAttack = 5, kStateGuard = 6;    // byte: 1 facing right, 0 left (swapped between the sides when they crossed)
// Knock-downs (the record's bytes, read every frame of a crouching heavy kick's knock-down, K groove): +0x006 is 1 (hit)
// from the hit, +0x007 the fall's phase: 1 in the air, 2 the frames it has landed (5), 3 the bounce, 4 lying, 5 getting
// up; free (+0x006 0) 76 frames after the hit. Both punches pressed on a frame of phase 2 (its first or its fourth;
// pressed in the air they did not start it) give the safe fall: +0x006 12 the next frame, free 15 to 16 frames sooner
constexpr uint32_t kRecordState = 0x006, kHitPhase = 0x007; // (routine_2, routine_3)
constexpr uint8_t kStateHit = 1, kStateSafeFall = 12, kPhaseLanding = 2;
constexpr uint16_t kSafeFallButtons = 0x0300; // LP and MP (JVS buttons 1 and 2)

// The groove gauge (16 bits, +0x9E) and the groove (byte, +0xA5: C A P S N K = 0-5), from the health (sp_gauge and
// gauge_type, the record's +0x1E6 and +0x1ED). The routine that adds to the gauge (0x0C0647C0, in super_calc, switching
// on the groove) stops each groove's at its own top, read from its branch
constexpr uint32_t kGauge = 0x9E, kGroove = 0xA5;
inline constexpr uint16_t kGaugeTop[6] = {168, 144, 192, 100, 216, 72};

// What the game is doing (one byte): 3 on the select screens and the attract, 1 from a match's first fight on, 0
// for a frame or so between (watched over a run from the title into fights)
constexpr uint32_t kScene = 0x0C2076D8;
constexpr uint8_t kSceneFight = 1;

// The match's record: a pointer to it at 0x0C2258B4 (0x0C2258B8 in every run so far). Its round clock: whole seconds
// (16 bits, 99 at the start, from a table by the time setting) and the frames left in the second (16 bits, from 59).
// Found by watching the writes to the seconds counter (routine 0x0C0569C8 / 0x0C0569DE sets both: round_timer_set,
// round_timer_type_set). (Sys, the pointer to the system work; round_timer0, round_timer1)
constexpr uint32_t kMatchPointer = 0x0C2258B4;
constexpr uint32_t kClockSeconds = 0x10C, kClockFrames = 0x10E;

// Boxes (the game's box test, 0x0C0652C2 hit_range_ck, and its caller 0x0C060BA4 pl_ck_sub, read for the layout;
// PLAYER_WORK's xyz, chr_dir, pat_tbl_ptr, head_tbl_ptr to oshi_tbl_ptr and atck_tbl_ptr, code_ptr). From the character's
// record (health - 0x148): x and y at +0x3E / +0x42 (16 bits, 384 x 224 units, y up), mirrored when byte +0xA4 is set;
// +0x17C points at the current selection, five bytes: head, body, legs (hurt boxes), push box, and a fifth, each an
// index into its table (pointers at +0x164, +0x168, +0x16C, +0x170, +0x174... for the first four); the attack box is
// the first 8 bytes of a 32-byte row of the table at +0x174, the row named by byte 9 of the current animation frame
// (+0xBC; 0 = none). A box: x offset (negated when mirrored), y offset, x half-width, y half-height (16 bits each;
// HIT_BOX). Where they are on the screen: kCamera below
constexpr uint32_t kRecordFromHealth = 0x148;
// What the characters throw (the routine that tests them against the characters, 0x0C064FA8 pshl_pl_check, read): a
// list, the first's pointer at 0x0C241848 (Hitck_chain_top), each the next's at +12 (work_next). A thing is tested
// while its byte +2 is set (in_screen), byte +0 is 1 (be_flag), byte +0x150 is 0 (no_hit_flag: it may still hit), byte
// +4 is 1 (routine_0: flying) and its animation frame (+0xBC) names an attack row (byte 9); the routine then hands it to
// 0x0C060BA4 with the other side's character, as it does a character: the same +0x3E / +0x42, +0xA4, +0xB1 (master_id,
// its side) and +0x174. Seen in a RAM dump: Ken's fireball the only thing on the list, its attack row's box 10 x 10.
// Two things meet (pshl_pshl_check, from the decompilation) by their head boxes (the frame's first box, +0x17C byte 0, in
// the table at +0x164), each in the air (+2), whole (+0 = 1), flying (+4 = 1) and of the two sides
constexpr uint32_t kThings = 0x0C241848;
constexpr uint32_t kThingNext = 12, kThingKind = 0, kThingActive = 2, kThingStep = 4, kThingSpent = 0x150;
constexpr uint8_t kThingThrown = 1, kThingFlying = 1;
constexpr uint32_t kThingClashSlot = 0; // (the box selection's head box)
// For the guard test the dummy's Standing and Crouching hold by (guard.cpp's WantsToGuard reads them so): the other
// side's record (+0x3B4, vs_player), the side a character or thing belongs to (+0xB1, master_id), in an attack (+0x1B3,
// pl_atck_flag), and the move's current frame (+0x3A8, frame_act: four bytes the animation's frame picks; its byte 3,
// yoke_no, is the frame's entry in the computer's dodge tables, below 0 none: an attack with none is not guarded from
// afar)
constexpr uint32_t kOpponent = 0x3B4, kSideByte = 0xB1, kAttacking = 0x1B3, kMoveFrame = 0x3A8;
// (The record's +0x19A, which a dump had made look like "the computer plays this side", is blade_use: set for a fighter
// whose attacks cut. The computer's side is kComputerPlays)
// The computer plays a side whose record byte +0x54D is set: the routine that reads each side's controls (0x0C0658F0,
// for each record from 0x0C0656DC) skips such a side, and the computer's routines (writing the controls at 0x0C0787CC)
// play it. Set on player 2's in a training fight, the computer plays player 2 from the next frame (pl_enemy_flag;
// pl_lever_set, move_player_work, em_atck_read). Read in a one-player game: player 2's 1, player 1's 0
constexpr uint32_t kComputerPlays = 0x54D;
// The computer's difficulty: the match record's +84 is the board's difficulty setting (0-7); as a round begins
// (0x0C078A24) the computer's level is taken from it by the table at 0x0C19C998 (5, 7, 7, 9, 14, 19, 23, 31) into the
// match record's +0x102, the computer's side's record +0x1E1 (0x0C078BAE) and, times 8, the 16-bit word at 0x0C25E0AC.
// Measured over a game against the computer from the coin, player 1 standing: hit 11 times at setting 0, 16 at 7.
// (Sys's nando1, nando and the record's pl_nando; nando_init, nando_em_set_sub)
constexpr uint32_t kDifficulty = 84, kMatchLevel = 0x102, kSideLevel = 0x1E1, kComputerLevelTimes8 = 0x0C25E0AC;
inline constexpr uint8_t kComputerLevels[8] = {5, 7, 7, 9, 14, 19, 23, 31};
constexpr uint32_t kPosX = 0x3E, kPosY = 0x42, kMirrored = 0xA4, kFrame = 0xBC; // (xyz's whole parts, chr_dir, code_ptr)
constexpr uint32_t kHurtTables = 0x164, kSelection = 0x17C, kAttackTable = 0x174;
constexpr uint32_t kCameraLeft = 0x576;
// Where the fight is on the screen: the game puts a character's sprite (the decompilation's spr_pos_get) at its place
// scaled to (x * 1.625, y * 2), seen through the fight's camera, cam_w[0] (CAM_WORK: its place, where it looks, its
// field of view in degrees, a shift of the picture in y). The camera looks straight ahead, from far enough that one unit
// is one pixel of the board's 640 x 480 (812.36 away at 43 degrees: 320 / tan(21.5) = 812.37; the Japanese disc 718.74
// at 48), and follows the fight: x the camera's middle times 1.625, y 95 with both on the ground, higher with a jump (107
// with one 92 up); the picture is shifted 0.41 of its half height down (the ground at 433.4 of 480, as the game's own
// spr_obj_disp has it). Read in training fights' RAM, both discs. So a point (x, y) is at 320 + (1.625 x - camera x) and
// 240 + 0.41 x 240 - (2 y - camera y), those differences times 320 / tan(half the view) / the camera's z (1 here). The
// boxes were drawn before from an estimate (the camera's left edge, the ground at 202 of 224): right on the ground in
// the middle, but 7% too tall, a little narrow at the edges, and up to 30 pixels high in a jump
constexpr uint32_t kCamera = 0x0C225CD0;
constexpr uint32_t kCameraX = 0x00, kCameraY = 0x04, kCameraZ = 0x08, kCameraView = 0x30, kCameraShiftY = 0x34; // (floats)
constexpr float kFightScaleX = 1.625f, kFightScaleY = 2.0f;
// How an attack has to be guarded: byte 0x15 of its 32-byte attack row (HIT_DATA's guard_ng; the table at +0x174, the
// row named by byte 9 of an animation frame): bit 0 not standing (a low), bit 1 not crouching (an overhead; every
// jumping attack seen has it), bit 2 not in the air; none either way. Read from the rows of moves played against a standing and a crouching guard (crouching HK, 01: hit the
// standing guard; crouching LK, 01, and LP, 00: guarded crouching; standing HP, 00: guarded standing; jumping attacks, 02)
// the hit routines around 0x0C06239C test its bit 0 (not read through). The
// animation frames are 20 bytes each, one after another (byte 0 the frames it lasts): the attack's row is read from the
// first frame ahead that names one, since an attack can land on the frame its box comes out
constexpr uint32_t kAttackGuard = 0x15, kFrameSize = 0x14, kFrameAttack = 9, kAttackRowSize = 32;
constexpr uint8_t kGuardLow = 0x01, kGuardHigh = 0x02;

// Who is in (one byte, the match record's +0x2C: bit 0 player 1, bit 1 player 2; RAM compared before either Start,
// after player 1's and after player 2's) (Sys's player_flag: the sides that started the game)
constexpr uint32_t kPlayersIn = 0x0C2258E4;
// The choice screens: which is up (one byte): 2 Groove Select, 7 Player Select, 10 Ratio Adjustment (the numbers
// between: their comings and goings); and, a byte for each player after it, where the player is on it: done at 3
// (the groove chosen), 11 (three characters chosen) and 4 (the ratios set). RAM read every 20 frames through the three
// screens, each player choosing in turn (SelectWork)
constexpr uint32_t kSelectScreen = 0x0C255930, kSelectStep = 0x0C255934;
constexpr uint8_t kScreenGroove = 2, kScreenPlayers = 7, kScreenRatio = 10;
constexpr uint8_t kGrooveDone = 3, kPlayersDone = 11, kRatioDone = 4;
// The match record's round step (byte +4): 3 the round's introduction, 4 from the frame the players have their
// controls (RAM compared every 10 frames of a fight's start, player 1 holding forward) (r_no_4)
constexpr uint32_t kRoundStep = 0x04;
constexpr uint8_t kRoundFought = 4;
// More of the match record, from the routines of the round's fight (games/cvs2/src/round.cpp, read from the code; the
// names, the decompilation's, s_play.c): +0x1C the round's frames (32 bits, game_timer), +0x32 holds the fight (not zero:
// the step's routine does nothing; here_busy_flag, a side joining in), +0x39 the clock's kind (3: no clock, as the
// Dreamcast's training sets it; timer_type), +0x106 the sides that have won the match (below), +0x107 the round decided
// (a byte, 1; round_clr_flag), +0x118 asks the clock and the knock-out test to run again in the frame (turbo_flag: the
// board's game speed runs a fight frame again), +0x11C holds the clock (16 bits: akebono_timer, the round's finish
// counting down from the finishing blow), +0x120 a count of frames (stops at 0xFFFFFFF0; stage_timer), +0x13B the round
// ended on time (time_over_flag), +0x13E no fighting (game_demo_flag: set before the call to fight and once a fighter is
// beaten, as the knock-out test does). In the player's record +0x1A8 holds the clock while set (either side's;
// pl_special_req, a super's start stopping the fight)
constexpr uint32_t kRoundFrames = 0x1C, kFightHeld = 0x32, kTimeSetting = 0x39, kRoundDecided = 0x107;
constexpr uint32_t kAgain = 0x118, kFinishTimer = 0x11C, kMatchFrames = 0x120, kRoundTimeUp = 0x13B, kNoFighting = 0x13E;
constexpr uint8_t kNoClock = 3;
// The routine that moves everything in the fight (game_move_sub), called once for each step of it: twice in a frame when
// kAgain is set, which the board's game speed does every few frames (every fourth at the new board's, counted at +0x119
// down from +0x11A; none with +0x117 at 0. Read from the code, turbo_check and body_main, and seen frame by frame)
constexpr uint32_t kFightStepRoutine = 0x0C056A24;
constexpr uint32_t kFreezesClock = 0x1A8;
// Who has won the match, for online sets (Game::matchResult, Game::versus). From the decompilation (s_play.c's
// game_round_next and stage_clr_check; the system work's stage_clr_flag, vs_flag, win_player): the match record's +0x106
// is the sides that have won the MATCH, a bit each (1 player 1, 2 player 2; 3 both, a draw), cleared as each match
// starts and set as a round's end is taken in only when the losing side has no member left (a single match: its rounds
// to win reached). The round's winner is +0x111 (0 player 1, 1 player 2, -1 none). +0x110 is set as a match starts when
// both sides were started by people (or in an event), cleared for one against the computer; and the computer plays a
// side whose record's +0x54D is set (kComputerPlays). Checked headless (NAOMICOMP_SET_LOG): a two-player ratio match of
// five rounds (round winners 1, 2, 2, 1, 2) kept +0x106 at 0 through the first four and set it to 2 as the fifth's end
// was taken in, player 2's team the one left (+0x103, the sides playing, lost player 1's bit with it), +0x110 at 1
// throughout; the match against the computer that followed (player 2 continuing) had +0x110 at 0. Another (a round of it
// won on time, +0x13B set) went to player 1 in its third round, +0x106 1. A one-player game, player 1 idle: the computer
// won the match, +0x106 2, +0x110 at 0 throughout. +0x106 stays set after the fights (cleared as the next match starts
// or the game ends), so it is read only while the scene (kScene) is the fights
constexpr uint32_t kMatchWon = 0x106, kVersus = 0x110, kRoundWon = 0x111;
// Each side's health from player 1's record (the knock-out test reads both from there)
constexpr uint32_t kHealthOneAt = 0x148, kHealthTwoAt = 0x148 + 0x5CC;
// The camera (match record, 16 bits): its middle, left and right edges in the stage (0, -192, 192 at a round's start;
// the left edge goes from -384 to 0), and the furthest a character stands (352: pushed into the right corner). (Past
// the system work's end, unnamed in the decompilation; the 3D camera that draws, cam_w, is kCamera above)
constexpr uint32_t kCameraMiddle = 0x52E, kCameraRight = 0x578;
constexpr int kCameraMost = 192, kWall = 352;
// The stage (one byte, the match record's +0x5D8): set as the order screen ends; kept at another from then until the
// fight, the game puts that one up on its Next Stage screen and fights there (RAM compared between fights on two
// stages, candidates poked). 0-10 in the order of kStageNames (11 and up hang at the versus screen) (stage_type)
constexpr uint32_t kStage = 0x5D8;
constexpr uint32_t kStageAt = 0x0C2258B8 + kStage; // (the match record where it has been in every run)
inline const char *const kStageNames[] = {"Aomori",          "Shanghai",         "Nairobi",          "Kinderdijk",
                                          "London",          "Barentsburg",      "New York",         "Osaka (stadium)",
                                          "Osaka (rooftop)", "Osaka (in flames)", "The blue grid"};
// The hidden characters (a cheat, Unlock everything): each player's team in its side's record, three characters'
// numbers and 0xFF (player 1 at 0x0C241D80, player 2 kSideStride on; found by the numbers of the teams chosen at the
// order screen and in the fight), each place showing the character under the cursor until chosen, and after them a
// byte for each place, 0xFF until it is chosen (RAM dumped through the select screen). The game has four more
// characters than its grid shows, whole and playable (put into a team before the order screen, each was shown and
// fought): Evil Ryu (0x0F) and Orochi Iori (0x1F), which the arcade game never offers, and Shin Akuma (0x2D) and God
// Rugal (0x2E, U. Rugal in the US), its bosses. Each is Ryu (0), Iori (0x11), Akuma (0x0D) or Rugal (0x19) chosen with
// Start held. (PLAYER_WORK's team_pl_type[4] and team_color[4]: the colour is chosen with the character, 0xFF before)
constexpr uint32_t kTeams = 0x0C241D80, kTeamChosen = 4;
constexpr uint8_t kNotChosen = 0xFF;
inline constexpr std::pair<uint8_t, uint8_t> kHiddenOf[4] = {{0x00, 0x0F}, {0x11, 0x1F}, {0x0D, 0x2D}, {0x19, 0x2E}};
// From the decompilation (gibletto/cvs2-naomi-dc, its US build: this program; names in tools/sym.py), checked in a
// training fight's RAM (Ryu C groove against Kyo P groove: Kyo's parry flag 1, guard most 38 = 48 x 0.8):
//
// The match record is the game's system work (Sys, 0x0C2258B8). The US program keeps the Dreamcast training's settings
// in it and its hit code obeys them: each side's guard setting (a byte a side, +0x12E, guard_type[2]), its gauge
// setting (+0x130, super_type[2]: 1 filled as the round starts, 2 refilled, 3 kept full; not used here yet) and its
// vitality setting (+0x132, life_type[2]: 1 kept at its pinch and refilled, 2 refilled, 3 no damage). The guard setting (hit.c's guard_ck, parry_ck, jd_ck): 1 guards for a second after each
// guarded or landed hit, 2 guards everything that can be guarded (standing or crouching as the attack needs, in the
// air in the groove that air guards), 3 at random, 4 parries everything (in the groove that parries), 5 at random, 6
// Just Defends everything (in the groove that does), 7 at random, 13 never guards (even holding back; the computer
// too). Its own code never sets them (they are cleared as a game starts)
constexpr uint32_t kSysGuard = 0x12E, kSysGauge = 0x130, kSysVital = 0x132;
constexpr uint8_t kGuardAfterHit = 1, kGuardAll = 2, kGuardRandom = 3, kParryAll = 4, kParryRandom = 5, kJustDefendAll = 6,
                  kJustDefendRandom = 7, kGuardNever = 13;
// The character's record (from health - 0x148): stun taken and the stun that dizzies (bytes +0x1A2, +0x1A3, stun_point
// and stun_max; cleared 180 frames after the last hit), the guard gauge and its most (signed bytes +0x1AD, +0x1AC,
// guard_point and guard_max: 48, less in P and K; the guard breaks below 0), dizzy (+0x19E, pl_piyo_flag), the groove
// (+0x1ED, gauge_type, 0-5 C A P S N K) and what it allows: a safe fall (+0x1EA, down_escape_ok, A N K), a delayed rise
// (+0x1EB, C P S: two punches held as the bounce lands add 15 frames lying), a parry (+0x1EF, blocking_flag, P), a Just
// Defend (+0x1F0, just_defence_ok, K)
constexpr uint32_t kStun = 0x1A2, kStunMost = 0x1A3, kGuardGauge = 0x1AD, kGuardMost = 0x1AC, kDizzy = 0x19E;
// The flag is up from the hit until the character is on its feet again; it then sways (the reaction's kind, +0x18A dam_r_no, at
// 6) for +0x200 frames, fewer with every press: the part mashing shortens
constexpr uint32_t kReactionKind = 0x18A;
constexpr uint8_t kReactionSwaying = 6;
constexpr uint32_t kGuardBroken = 0x1A5, kGuardBreakTimer = 0x1A6; // (guard_break_flag set as the guard breaks; grd_disable: the break lasts 60 frames on the ground, the gauge full again at once)
constexpr uint32_t kGrooveType = 0x1ED, kSafeFallOk = 0x1EA, kDelayOk = 0x1EB, kParryOk = 0x1EF, kJustDefendOk = 0x1F0;
constexpr uint8_t kPhaseBounce = 3;
// The fifth byte of a frame's box selection (+0x17C) is the box the character can be thrown by (FRAME_BOX's catch), an
// index into the same table as the push box (+0x170, oshi_tbl_ptr); 0 none
constexpr uint32_t kThrowBoxSlot = 4, kPushTableSlot = 3;
// More of the character's record, for the training features (all named by the decompilation, read in its pl_nml.c, hit.c and
// pl_act.c): the custom combo going on (A groove; 16 bits, +0x15E, oricom_flag: what is left of it, from the gauge as it
// started, 144 at most, a frame at a time; the gauge follows it, so a gauge filled again meanwhile is emptied with it),
// whether it is being thrown (+0x162, catch_flag: -1 thrown, 1 throwing), in a jump (+0x15B, jump_flag), hit out of an
// attack (+0x163, counter_flag, and +0x256, counter_req: a counter hit does a fifth more damage and stun; cleared before
// each frame's hits), the state before it was hit (+0x1D3, keep_r_no1: 1 reeling already, 3 thrown), and the attack rows
// of its two normal throws (+0x1BD, +0x1BE, nage_no_P and nage_no_K; 0 none). A throw takes when its row's box touches,
// across only, the box the other can be thrown by (catch_ck_0)
constexpr uint32_t kCharacterId = 0x001; // (pl_type)
// Whether a character can be hit at all (vs_no_hit_ck, 0x0C060E94, read): its first byte (be_flag) 1, each of these bytes 0
// (thrown or throwing; four that count or hold a time it can't be hit, +0x153 a roll's, down to 0 as it ends; dizzy and not on
// its feet yet) and byte 8 of its animation's frame not 0. The game asks it for a character's attack and for a thing's
inline constexpr uint32_t kCantBeHit[6] = {0x162, 0x144, 0x259, 0x145, 0x153, 0x19E};
constexpr uint32_t kFrameHurt = 8;
// The parry and the Just Defend (blocking_ck and jd_ck, 0x0C06F060 and 0x0C06F272, read): a fresh tap opens a window that counts
// down a frame at a time, and an attack that touches the character while it is open (blocking_ok_ck, jd_ok_ck) puts it in the parry's
// state or the Just Defend's (+0x006, blocking_set and jd_set). The windows: a parry's three from +0x1C1 (forward on the ground, down,
// forward in the air), 6 as they open and 5 more (3 in the air) as the stick is let go; a Just Defend's three from +0x1CA (back,
// down and back, in the air), 8, closed as it is let go: back is held into the hit. (Watched a frame at a time.) The roll's state, and a
// special's: a special that comes out of the roll's first frames keeps the roll's time nothing can hit it (+0x153, kCantBeHit): a
// roll cancel. Its button works 1 or 2 frames after the roll's two, and not 3 (swept, Ryu's fireball)
constexpr uint32_t kParryWindows = 0x1C1, kJustDefendWindows = 0x1CA, kRollSafe = 0x153;
constexpr uint8_t kStateParry = 13, kStateJustDefend = 18, kStateRoll = 10;
constexpr int kRollCancelFrames = 2;
constexpr uint32_t kCustomCombo = 0x15E, kCaught = 0x162, kJumping = 0x15B, kCounterHit = 0x163, kCounterAsked = 0x256,
                   kWasState = 0x1D3, kThrowRows = 0x1BD;
constexpr int kCustomComboMost = 144;
// Where the game settles a hit that was not guarded (no_guard_set: r4 the attacker's work, r5 the one hit's), before it
// looks whether it is a counter hit; and that routine's first two instructions, to know it by
constexpr uint32_t kHitTaken = 0x0C06181C;
// The vitality setting's 2 (total_calc, read): a hit leaves the health at 0 at the least, and nobody is knocked out. (The
// Dreamcast fills it again too; the arcade program does not)
constexpr uint8_t kVitalNoKnockOut = 2;
// The throw techs (pl_nml.c): in the first frames of being thrown, the stick forward or back and a heavy button freshly
// pressed. Guard cancels, in guard stun and where the groove has them (+0x1F5 gc_attack_ok, +0x1F6 gc_roll_ok), for a level
// of the gauge: forward with MP and MK an attack, LP and LK a roll
constexpr uint32_t kCancelAttackOk = 0x1F5, kCancelRollOk = 0x1F6;
// The characters' names by number (the teams' numbers; the record's +0x001), for the frame data log
inline constexpr const char *kCharacterNames[] = {
    "Ryu", "Ken", "Chun-Li", "Guile", "Zangief", "Dhalsim", "E. Honda", "Blanka", "Vega", "Sagat", "M. Bison", "Sakura", "Cammy",
    "Akuma", "Morrigan", "Evil Ryu", "Kyo", "Iori", "Terry", "Ryo", "Mai", "Kim", "Geese", "Yamazaki", "Raiden", "Rugal", "Vice",
    "Benimaru", "Yuri", "King", "Nakoruru", "Orochi Iori", "Balrog", "Dan", "Joe", "Eagle", "Maki", "Kyosuke", "Athena", "Chang",
    "Todoh", "Rock", "Hibiki", "Haohmaru", "Yun", "Shin Akuma", "God Rugal", "Rolento"};

// The board's settings (the test menu's GAME CONFIGURATION), as the game takes them from its settings memory into the
// system work at power on (o_sub1.c's sys_conf_set) and reads them from there: bytes at Sys + these. Difficulty 0-7
// (copied for the computer as a game starts), damage level 0-3, timer speed 0-3, game speed 0-4 (its speed taken as a
// game starts: 0, 3, 5, 6 or 7 extra frames), continue 0/1, join-in (+0x3F: 1 a second player may not join), event
// (both sides start together, no continue) and the battle type (+0x4E: 0 ratio, 1 single, 2 3 on 3; the test menu's
// order is ratio, 3 on 3, single). A new US board (the test program's table for its country): difficulty 1, damage
// level 1, timer speed 1, game speed 2, continue on, join-in on, event off, ratio. (nando0, timer_level, damage_level,
// turbo_mode, continue_on, here_disable, event_flag, battle_type)
constexpr uint32_t kSysDifficulty = 0x37, kSysTimerSpeed = 0x38, kSysDamage = 0x3A, kSysGameSpeed = 0x3D, kSysContinue = 0x3E,
                   kSysNoJoin = 0x3F, kSysEvent = 0x36, kSysBattle = 0x4E;
constexpr uint32_t kSys = 0x0C2258B8; // (the system work, SystemWork; the pointer at kMatchPointer, Sys, always holds it)
// The game's short names for the six buttons, in JVS order (game.cfg's buttons)
inline constexpr const char *kButtonNames[6] = {"LP", "MP", "HP", "LK", "MK", "HK"};

} // namespace naomicomp::cvs2
