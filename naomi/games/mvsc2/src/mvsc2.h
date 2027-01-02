// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Marvel vs. Capcom 2 (set mvsc2): what is known of its RAM, with how it was found (games/mvsc2/PROGRESS.md)
//
// Names: the decompilation of this program (gibletto/mvc2-naomi-dc; tools/symbols.sh, tools/sym.py) names the game's
// structures, and each fact below gives its name in brackets: a character's record is its PLAYER_WORK (pl_work, six of
// them), the round record is vs_sys_work (VS_SYS_WORK), the camera scr_work (SCR_WORK), the system work SystemWork (Sys
// its pointer). Names only: the code here is our own (docs/READABLE.md)
#pragma once

#include <cstdint>

namespace naomicomp::mvsc2 {

// The credits (one byte): 0 → 1 → 2 with each coin; held at 1 a game starts with no coin (RAM compared around coins)
constexpr uint32_t kCredits = 0x0C3451F4;
// What the game is doing (one byte): 0 title and attract, 2 character select, 1 a fight (RAM compared over title,
// two selects and a fight, then read at 13 frames of one run)
constexpr uint32_t kScene = 0x0C2D9267;
constexpr uint8_t kSceneFight = 1;
// Who is in (one byte: bit 0 player 1, bit 1 player 2; RAM compared before either Start, after player 1's and after
// player 2's) (SystemWork's entry_side: each side from joining to its game over)
constexpr uint32_t kPlayersIn = 0x0C2D6FA0;
// The character select (scene 2; the scene is 2 again for the versus screen after it). In each player's first team
// record (slot 0, slot 1) while it is up: +0x1E the characters chosen (0-3), +0x06 what the player is doing between
// them: 0 choosing a character, 1 its assist type, 2 the speed (after the third), 3 the speed chosen (done). Player 2
// is done at its third character's assist type: the speed is player 1's. (RAM read every 60 frames of a select, and
// --watch over both players' choices)
constexpr uint8_t kSceneSelect = 2;
constexpr uint32_t kSelectCount = 0x1E, kSelectDoing = 0x06;
constexpr uint8_t kSelectDone = 3;
// The round's step (one byte): 2 the characters coming in, 3 "READY", 4 from "FIGHT" on, the players with their controls
// and the clock running (RAM compared every 10 frames of a fight's start; 4 comes 200 frames after 3) (vs_sys_work's
// vs_st)
constexpr uint32_t kRoundStep = 0x0C2F8338;
constexpr uint8_t kRoundFought = 4;
// The round's record (the step its first byte; read from the routines that run the steps, games/mvsc2/src/round.cpp):
// +0x03 set when the clock ran out, +0x12 the step's countdown (16 bits), +0x18 the sides' characters (three record
// pointers each, player 1's side first: slots 0 2 4, then 1 3 5), +0x3E the round's result (0 player 1's side won, 1
// player 2's, 0xFF a draw). (VS_SYS_WORK's time_over, vs_timer, team_w, winner_id)
constexpr uint32_t kRound = kRoundStep;
// Turbo: the round's record has at +0x30 how often a frame runs the fight twice (4 at turbo, every fourth frame; 0
// never), at +0x31 the count down to the next and at +0x32 0xFF in a frame that did (read from the game's loop, play_move,
// and seen frame by frame). The routine that moves everything in the fight (all_work_move) is called once for each step
constexpr uint32_t kFightStepRoutine = 0x0C0382A4;
constexpr uint32_t kRoundTimeUp = 0x03, kRoundCountdown = 0x12, kRoundTeams = 0x18, kRoundResult = 0x3E;
// A pointer to a record of the game's (its +0x8B read by the round's end on time: games/mvsc2/src/round.cpp). (Sys, the
// pointer to the system work; +0x8B vs_flag: two people are playing)
constexpr uint32_t kGameRecordPointer = 0x0C2D6F84;
// The camera across (floats: the middle of the picture in the stage, 0 at a round's start). Each frame 0x0C024F0E
// (scr_x_normal) moves its aim (0x0C2D930C, scr_work's eye_goal) to keep both on-stage characters (pointers at
// 0x0C282F9C, 0x0C282FA0) within 200 of it (to their middle once they are more than 400 apart), holds it within the
// stage's limits (0x0C025A9C, scr_x_limit; the most it goes either way at 0x0C263588, 960), and 0x0C025628
// (scr_eye_x_set) moves the camera (0x0C282FA4, 0x0C2D926C: scr_work's eye) an eighth of the way there. Its other copies:
// 0x0C282FB0, 0x0C2D9278 (the eye as it was last frame), 0x0C2D92B4, 0x0C2D92C0 (target, where it looks, and last
// frame's), 0x0C2D9318 (target_goal); the picture's edges 0x0C2D92E8 / 0x0C2D92EC (scr_left, scr_right: 320 either side). A player pushed into the right corner stands at 1245 (285 past the camera's most).
// Training's Start over sets them all with the players in a corner
inline constexpr uint32_t kCameraCopies[] = {0x0C282FA4, 0x0C282FB0, 0x0C2D926C, 0x0C2D9278,
                                             0x0C2D92B4, 0x0C2D92C0, 0x0C2D930C, 0x0C2D9318};
constexpr uint32_t kCameraLeftEdge = 0x0C2D92E8, kCameraRightEdge = 0x0C2D92EC, kCameraLimit = 0x0C263588;
constexpr float kCameraHalfWidth = 320.0f, kWallPastCamera = 285.0f, kCornerApart = 100.0f;
// The stage (one byte, stage_no): written once as the versus screen begins, by 0x0C030190 (stage_no_set), and read as
// the fight is set up. That routine picks it from the table at 0x0C23B168 (rows of 8 stage numbers): with the game
// record's +0x84 | +0x85 at 3 (Sys's play_side and new_side: the sides people play; a fight against the computer, and a
// training session's) a random row 0-3 and column 0-5; at 1 or 2 a row from the first or second character's +0x510
// (route_no, its arcade route) and the column the record's +0x81 (stage_cnt, the fight on the route). Stage 8 (the
// boss's) also sets the record's +0xAB (boss_flag), which the routine clears for the others. Found from the Dreamcast release's notes (mountainmanjed/marvelous2,
// STG_ID 0x8C26A95C, shifted by the constant above) and checked with NAOMICOMP_WATCH (a training session's random pick
// was 5, the cave). Kept at 0-8 from the select on, each gave the stage named in kStageNames (headless pictures of the
// fight); 9, 12 and 13 (the Dreamcast's other versions of the stages) left the board at the versus screen or barely
// running, so the others are left out
constexpr uint32_t kStage = 0x0C2D96A4;
inline const char *const kStageNames[] = {"Airship", "Desert", "Factory", "Carnival", "Swamp", "Cave", "Clock tower", "Ice river", "Abyss"};
// Player 1's controls as the game decoded them from the JVS board (sw_work + 1)
constexpr uint32_t kPlayer1Inputs = 0x0C2D6F25;

// The game's short names for the six buttons, in JVS order (game.cfg's buttons)
inline constexpr const char *kButtonNames[6] = {"LP", "HP", "A1", "LK", "HK", "A2"};

// The six characters' records (team slots; player 1 in 0, 2, 4, player 2 in 1, 3, 5), each 0x5A4 bytes: found in a
// fight by their opponent pointers (+0x20C, target_w: the other team's point character) pointing at each other. Offsets
// from the Dreamcast disassembly's notes (mountainmanjed/marvelous2 via the NAOMI decompilation's docs/PLAYER.md; facts
// only); the names in brackets are the decompilation's PLAYER_WORK's (pl_work, 0x0C2D7088)
constexpr uint32_t kCharacters = 0x0C2D7088;
constexpr uint32_t kCharacterSize = 0x5A4;
constexpr uint32_t kActive = 0x000;      // byte: on the stage (be_flag)
// The two characters being played, player 1's and player 2's (pointers to their records, which the camera keeps in the
// picture). Not the first of a side's slots on the stage: after a tag that can be an assist's. Watched through tags to the
// second and the third character and an assist called after each: they go to the character that comes in as the tag
// begins (both still on the stage) and stay there while an assist is out
constexpr uint32_t kPlayed = 0x0C282F9C;
constexpr uint32_t kCharacterId = 0x001; // byte (pl_type)
constexpr uint32_t kState = 0x005;       // byte: 0 free, 2 attacking, 3 being hit (set on the frame health drops,
                                         // held through hitstun; --watch in a fight) (routine_1, one of four nested
                                         // steps, routine_0 to routine_3 at +4)
constexpr uint8_t kStateHit = 3, kStateThrowing = 1, kStateThrown = 2; // (routine_1: PL_DAMAGE, PL_CATCH, PL_CAUGHT)
constexpr uint32_t kSubState = 0x006;    // byte: 1 while held in guard (or hit) stun, 2 the frame it ends (routine_2)
constexpr uint32_t kMove = 0x1D0;        // byte: the move or reaction being played, 0 when free (act_st, the player's
                                         // act; Ruby Heart's standing LP: 20 for 16 frames)
// The acts (kMove's values, the decompilation's pl_def.h) the training features tell apart: stunned (dizzy: mashed out of,
// each new stick direction taking 2 and each button 1 from what is left, kMash), getting up, guarding (on the ground, in
// the air), a normal, special, super or command attack, a throw, lying on the floor, coming in or leaving (a tag, an assist: read every
// frame of both, 75 frames from the tag's buttons until the one who came in is free)
constexpr uint8_t kActDizzy = 12, kActAirRecover = 15, kActGetUp = 17, kActGuard = 18, kActAirGuard = 19, kActNormal = 20, kActSpecial = 21,
                  kActDown = 23, kActSuper = 29, kActThrow = 30, kActCommand = 34, kActTag = 28;
// The stun (one byte, stun_cnt): 80 counting down; a heavy enough hit that takes it to 0 throws its character into the
// air (dm_no 3), a lighter one stops at 1; full again a while after the last hit. Each hit's record takes its points and a
// random few. (Dizzy, act 12, comes from the moves that crumple)
constexpr uint32_t kStunLeft = 0x1E1;
constexpr uint8_t kStunFull = 80;
// Frames left of guard stun and of a hit's freeze (one byte each: guard_timer, hit_stop)
constexpr uint32_t kGuardTimer = 0x1DE, kHitFreeze = 0x1A0;
constexpr uint32_t kAnimation = 0x158; // 16 bits: the animation playing (char_no), which names a move for the frame data log
constexpr uint32_t kHealth = 0x420;      // 16 bits, 144 full (vital_new)
constexpr uint32_t kRedHealth = 0x424;   // 16 bits: what can come back while tagged out (vital_red)
constexpr uint32_t kIsComputer = 0x525;  // byte (set on player 2's three in a training fight, the computer plays them;
                                         // cpu_flag)
constexpr uint32_t kFacing = 0x1D2;      // byte: 1 facing right, 0 left (pl_dir; checked in a fight)
constexpr uint16_t kFullHealth = 144;
// The computer's difficulty: the board's setting (a 16-bit word, from the test menu's DIFFICULTY: the settings' copy at
// 0x0C283FD9, then the game record's +79 and +131), then its level, a 16-bit word that the computer's routines compare
// with their tables' thresholds (0x0C0509D0 and its like). The level starts each fight at 0 and rises with the fight's
// seconds (0x0C039514, in cpu_level_time); 31 when the record's +46 is set (Sys's cpu_level_max). Measured with the computer on player 2 in a training fight
// (6,000 frames, player 1 standing): hit 23 times at level 0, 42 at 31; the board setting alone (0 or 7) changed nothing
constexpr uint32_t kComputerDifficulty = 0x0C2F8478, kComputerLevel = 0x0C2F847A;
// From the decompilation (gibletto/mvc2-naomi-dc; tools/sym.py): 0x0C2F8478 is cpu_level_work, whose first word is the
// row of the level tables (how fast the level rises), taken as each game starts from the board's DIFFICULTY (with the
// computer's mashing) and 0 once in 128 games; so the setting alone at a fixed level changed nothing above. (The board's
// DIFFICULTY goes into the system work's renda_level, "the mashing level", copied to cpu_renda_level as each game
// starts: sys_task.c, game.c, cpu_level.c)
//
// The board's settings (the test menu's GAME CONFIGURATION), as the game takes them from its settings memory into the
// system work at power on (sys_task.c) and reads them there: bytes at kSys + these. Difficulty 0-7 (+0x4F, copied for
// the computer as each game starts), damage level 0-3 (+0x1B), timer speed 0-3 (+0x46), game speed (+0x49: 0 the
// players pick, 1 normal, 2 turbo), continue (+0x44), event (+0x2A: both sides start together, no continue) and join-in
// (+0x4A: 1 no one may join). A new US board: difficulty 1, damage 1, timer speed 1, players pick, continue on, join-in
// on, event off (the test program's table). (renda_level, damage_level, time_speed, speed_fix, cont_enable,
// event_flag, no_challenge_flag)
constexpr uint32_t kSys = 0x0C2D6F88, kSysPointer = 0x0C2D6F84; // (SystemWork, Sys)
constexpr uint32_t kSysDifficulty = 0x4F, kSysDamage = 0x1B, kSysTimerSpeed = 0x46, kSysGameSpeed = 0x49, kSysContinue = 0x44,
                   kSysEvent = 0x2A, kSysNoJoin = 0x4A;
constexpr uint16_t kComputerLevelMost = 31;

// What the board unlocks (characters and their extra colours) as it is played: the game keeps a record of 64 bytes in
// the board's backup memory (twice, at 0x218 and 0x258, with two headers of 16 bytes before them at 0x1F8 and 0x208
// whose first words are the records' checks: CheckOf in game.cpp), read into RAM at start-up (the record at 0x0C283F94)
// and into a live copy the screens read, whose address is at 0x0C2D6F84. In the live copy +48 and +52 hold a bit for
// each character unlocked and +56 and +60 one for each character's extra colours (the record's +32 to +44 the same). A
// character can be chosen when its bit is set there or in the ones every board starts with (0xC0FCFAFF and
// 0x01803300): 56 in all, the bits of +48 but 24 to 26 and the first 27 of +52. Each level the board goes up (its EXP,
// the record's +28, as coins and time add to it) sets one more at random, a character first and then its colours (the
// routine at 0x0C0229D2, char_open_all, read from the code; the RAM copies and the backup memory compared as levels went
// up). (The RAM record is book, BOOK_WORK: +28 point, +32 char_open; the live copy is the system work, Sys's
// char_open0 and char_open1)
constexpr uint32_t kUnlocksAt = 0x0C2D6F84;   // (the live copy's address)
constexpr uint32_t kUnlockWords = 48;         // (+48 characters, +52 more, +56 colours, +60 more)
constexpr uint32_t kUnlockMasks[4] = {0xF8FFFFFFu, 0x07FFFFFFu, 0xF8FFFFFFu, 0x07FFFFFFu};
constexpr uint32_t kSavedRecords[2] = {0x218, 0x258}, kSavedChecks[2] = {0x1F8, 0x208}; // (in the backup memory)
constexpr uint32_t kRecordSize = 0x40, kSavedUnlocks = 0x20;
// The round's clock: counts down from 99 about once every 100 frames (RAM compared between frames 6000 and 7000; the
// second follows the first) (vs_sys_work's round_time, and cpu_time, the copy the computer reads)
constexpr uint32_t kClock = 0x0C2F8378;
constexpr uint32_t kClockShown = 0x0C2F83BE;
// The hyper combo gauges, per side (player 1, player 2): the bar's fill within the current level, 16 bits, 0-143 (the
// bar is drawn at fill / 144: the decompilation's func_0c1c21d8, names only), and the level, a signed byte, 0-5 (5 =
// MAXIMUM, the bar pulses). Poking 0x90 into the fill raised the level by one (vs_sys_work's gauge[2] and
// gauge_level[2]; each character's record points at its side's)
constexpr uint32_t kGaugeFill = 0x0C2F838E;
constexpr uint32_t kGaugeLevel = 0x0C2F8392;
constexpr int kGaugeMaxLevel = 5;

// Hit and hurt boxes (the game's box test, 0x0C037F50 box_ck, read for the layout; names from the decompilation: the
// record's hit_box_tbl, frame_box, pos, scale, disp_x, disp_y, disp_dir):
// - the record's +0x170 points at the character's boxes, 8 bytes each: x offset, x half-width, y offset, y half-height
//   (16 bits each, in 384 x 224 units: x times 5/3, y times 15/7 to the 640 x 480 world)
// - +0x1C0 points at the current selection (16 bytes): 16 bits at +0 the attack box (Ruby's st.LP: box 32, forward
//   at arm height), byte +2 the box grabs are tested with, 16 bits at +4, +6, +8 and +0xA the hurt boxes (+0xA only
//   if not 0)
// - a box's centre: x_pos (+0x34) + x offset (mirrored when +0x130 is not 0), y_pos (+0x38) + y offset (up is
//   negative, as on the screen), both scaled
//   by the sprite's scale (+0x50, +0x54)
// - the character's place on the screen (640 x 480): +0xE0, +0xE4 (x_pos - 640 with the camera as it was)
constexpr uint32_t kXPos = 0x34, kYPos = 0x38, kScaleX = 0x50, kScaleY = 0x54, kScreenX = 0xE0, kScreenY = 0xE4;
constexpr uint32_t kMirrored = 0x130, kBoxTable = 0x170, kBoxSelection = 0x1C0;
// What the hit test goes through (0x0C037822 hit_ck_side, read, with the routine that fills it, 0x0C037D0C
// hit_work_set): two lists, one a side (an object's byte +2, pl_no), of up to 94 pointers each at 0x0C2F6834
// (hit_work_w; 0x178 bytes a list), their counts two bytes at 0x0C2F6B24 (hit_work_cnt). Every object that can hit or be hit puts itself on its side's list each frame: the characters on the
// stage, an assist while it is out, and each thing thrown (records of the same layout elsewhere in RAM, byte +3 at 1:
// the same +0x34 / +0x38, scales, +0x130, +0x170 and +0x1C0; +0x170 is its character's table). After the test
// 0x0C037CDC (hit_work_next) copies the counts to 0x0C2F6B26 (hit_work_old) and clears them, so that copy is the
// frame's. The test takes each object of one list as the attacker (+0x19C not 0, +0x19E 0: set once it has hit; bits
// 1-2 of +0x19C its kind, 0 a character, 1 a thing thrown; atck_flag and hit_flag) against each of the other's (+0x19D
// not 0, +0x19F 0: dm_flag, hit_box_no), unless the table at 0x0C22F170 rules the pair of kinds out (a character's
// attack does not hit a thing thrown; a thing thrown hits characters and other things thrown), and 0x0C037918
// (hit_ck_work) tests the attacker's attack boxes (the selection's +0 and, when above 0, +2;
// below 0 it is the grab's) against the four hurt boxes. The low 13 bits of each are the box, the rest flags (the
// tests mask with 0x1FFF). A thing's place on the screen (+0xE0, +0xE4) is its character's on the frame it is made.
// Seen in RAM dumps of a Cable / Cable training fight: his gun's shot, the eight parts of a Viper Beam, Ruby Heart
// called as an assist and her water column on player 1's list with Cable, each thing with an attack box (and the
// shot and the beam's parts a hurt box)
constexpr uint32_t kHitLists = 0x0C2F6834, kHitListSize = 0x178, kHitListMost = 94, kHitListCounts = 0x0C2F6B26;
constexpr uint32_t kCanHit = 0x19C, kCanBeHit = 0x19D, kHasHit = 0x19E;
// The character a thing belongs to (+0x18, a pointer to its record: read every frame of Ruby Heart's special and of two
// assists' things). A thing can be on the other side's list, to touch its own side's character: an assist that heals throws one
constexpr uint32_t kOwner = 0x18;
constexpr uint16_t kBoxIndex = 0x1FFF;
// The push boxes (the pushing apart, pl_push, read): four more in the character's box table, at byte 0x7E0 (PUSH_BOX), one for each
// stance (kStance: standing, crouching, in the air, down). Throws (the same selection): +2 below 0, its low 13 bits the box
// the character throws with (there while it is free to throw, and in a throw's frames); +0xC and +0xE the boxes it can be
// thrown by (catch_box), 0 none. A push box is measured up from the feet (the four of a character: 46 up and 46 half its height
// standing, 75 and 24 in the air), the other boxes down (their middles below 0): the picture had them under the floor
constexpr uint32_t kPushBoxes = 0x7E0, kSecondBox = 2, kThrownByBox = 0xC;
// The frames a move can hit on are the ones whose selection has an attack box (+0, or +2 above 0), as the test asks: Ruby
// Heart's standing heavy punch 2, her standing light kick 3. (+0x140 was read for it until 2026-12-26: 0x80 on seven
// of that punch's frames and none of that kick's.) What +0x140 says (cg_prm, a number the animation's frame gives the
// program): on a frame with 0x80 the move runs on through the freeze of its hit, and stands still on the first without
// (the punch whiffed 44 frames, 7 of them so; on a hit with a freeze of 12, 49)
constexpr uint32_t kFrameProgram = 0x140;
constexpr uint8_t kRunsInFreeze = 0x80;
// Attacks (the game's hit handling at 0x0C047DB2, in pl_damage, and its guard test 0x0C048712 guard_ck, read): the
// record's +0x174 (hit_data_tbl) points at the character's attack records, 28 bytes each; +0x1A1 (atck_no) is the one
// its current attack uses (the game puts that record's address in the other character's +0x1BC, hit_data_adrs, when it
// lands). The record's byte 2: bit 3 set, it cannot be guarded; its
// low four bits how it has to be guarded: 0 either way, 2 standing (crouching only without the stick held down: an
// overhead; jumping attacks), 4 crouching (or with the stick held down: a low). The test also asks the guarding
// character to be free (+0x005 0) in its guard move (+0x1D0 18 or 19); +0x1F9 is its stance (0 standing, 1 crouching,
// 2 in the air, 3 down; pl_stance). Seen headless: a crouching heavy kick hit a dummy guarding standing and was guarded by one
// guarding high or low as needed (crouching); against a jump-in the latter stood up
constexpr uint32_t kAttackTable = 0x174, kAttackIndex = 0x1A1, kAttackSize = 28, kAttackGuard = 2;
constexpr uint8_t kGuardHow = 0x0F, kGuardStanding = 2, kGuardCrouching = 4, kUnguardable = 0x08;
constexpr uint32_t kStance = 0x1F9;
constexpr uint8_t kStanceAir = 2, kStanceDown = 3;
// Getting up (the knocked-down states' routines, 0x0C03CAF8 caught_blow_down and the like for each kind of fall, read;
// +0x235 fly_screen_flag, +0x236 ukemi_flag, the recovery still open, -1 once too late): a character
// lying down (being hit, +0x1F9 3) gets up where it fell when its fall's animation ends (move 23, then 17); with +0x236
// below 0 (and +0x235 clear, health left) it rolls away at once instead (move 17, +0x006 2). The hit sets +0x236 to
// 120; a player's way to roll (sjump_ukemi_ck, com_ukemi: named and read since) is back, down-back, down and an attack
// while being hit, which sets it to -1; for a computer player (+0x525) 0x0C04DAAE (em_rate_ck) chooses (-1 or 0). Nothing but
// that motion was seen to change a knock-down (buttons, back, forward, both, mashed, from the hit to getting up: a crouching heavy
// kick's took 65 frames, free where it fell, whatever was pressed); a launch's fall ends with the game's own recovery
// in the air (move 15). With +0x236 set below 0 as it landed, the same knock-down rolled about 500 back, free 71 frames
// after the hit
constexpr uint32_t kGetUpRoll = 0x236;
// A guard in the air (jump_atck_ck 0x0C044AA0 and pl_guard_ok 0x0C044A4A, read): +0x210 not 0, a character in the air
// can guard there no more until it lands. Seen after a snapback: the character coming in guarded a jump's heavy punch, was
// out of it 24 frames later and 7 frames above the floor with +0x210 at 1.
// A delayed hyper (pl_delay_hyper_ck 0x0C045E3C, read) is taken only in a hyper (act 29), and not in all of it: of one
// of 98 frames, the partner's buttons 59, 69 and 79 frames in were taken, 39, 85 and 91 were not. On the frame it is, the
// partner is the character played (kPlayed) and the first one's act is kActTag
constexpr uint32_t kAirGuardSpent = 0x210;
constexpr float kBoxScaleX = 5.0f / 3.0f, kBoxScaleY = 15.0f / 7.0f;

// The characters' names by number (kCharacterId; the decompilation's fighter.h), for the frame data log
inline constexpr const char *kCharacterNames[] = {
    "Ryu", "Zangief", "Guile", "Morrigan", "Anakaris", "Strider Hiryu", "Cyclops", "Wolverine", "Psylocke", "Iceman", "Rogue",
    "Captain America", "Spider-Man", "Hulk", "Venom", "Doctor Doom", "Tron Bonne", "Jill", "Hayato", "Ruby Heart", "SonSon", "Amingo",
    "Marrow", "Cable", "Abyss (first)", "Abyss (second)", "Abyss (third)", "Chun-Li", "Mega Man", "Roll", "Akuma", "B.B. Hood", "Felicia",
    "Charlie", "Sakura", "Dan", "Cammy", "Dhalsim", "M. Bison", "Ken", "Gambit", "Juggernaut", "Storm", "Sabretooth", "Magneto",
    "Shuma-Gorath", "War Machine", "Silver Samurai", "Omega Red", "Spiral", "Colossus", "Iron Man", "Sentinel", "Blackheart", "Thanos",
    "Jin", "Captain Commando", "Wolverine (bone claws)", "Servbot"};

} // namespace naomicomp::mvsc2

namespace naomicomp::model {
struct Description;
}
namespace naomicomp::colours {
struct Description;
}
namespace naomicomp::mvsc2 {
const model::Description &Viewer(); // the model viewer's facts (model.cpp)
const colours::Description &Colours(); // the color editor's facts (model.cpp)
}
