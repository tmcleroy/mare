# Capcom vs. SNK 2 (NAOMI GD-ROM, set cvs2): progress

## State (2026-11-05)

- Boots through the real NAOMI BIOS and the GD-ROM DIMM board: version screen (010804 USA), attract (Groove Point
  ranking), title, Groove Select, character select and fights (the board's setting asks two credits per game). App:
  Capcom vs. SNK 2.app in /Applications (launcher + game, GPU renderer, 1-4x).
- CPU: translated SH-4 (34,090 blocks, each version of code loaded over other code kept: recorded through boot,
  attract, the test menu and, with GAME=cvs2 tools/explore.sh, random training sessions on every stage, games against
  the computer and two-player games). Interpreted (2026-11-05): none over check.sh's 1,600 frames (was 898,687) and
  the checks' recipe (was 5.27M of 214M); 0.019% over three held-out 15,000-frame random games (was 1.32%: 649K of 3.41B blocks, from 45.0M), the code of
  characters no recording picked. tools/check.sh: translated and interpreted the same (1,600 frames, and 4,000 of a
  random training session).
- Features: free play (Enhanced), training (health refill, infinite time and meter, input display, dummy, damage and combo readout, dummy record and replay, frame data on hit, hit boxes),
  resolution. The dummy was checked with player 2 joined (Ryu vs Kyo, crouch guard).
- Widescreen (the toolkit's `widescreen`, docs/VIDEO.md): fights in 16:9, the stage drawn past the board's edges, the
  HUD moved to the edges (the model walker 0x0C030458's layers 5 and 6, the text from 0x0C02EBE0) or kept in place, the
  wipe between screens (layer 9) stretched across; other screens pillarboxed. Seen in the Ryu / Balrog fight on the
  desert stage, GPU and software renderer (the desert's sky is a quad over exactly the board's picture, stretched
  across the wide one). Since 2026-11-05 the announcements (ROUND N, FIGHT, KO, the diamonds' wipe; layer 6 with the
  gauges) stay whole in the middle (`video_wide_centre`), and the picture stops where the stage does (black bars past
  it: the ice stage's backdrop is painted black at its top right, the desert's and London's sky ends at the top
  left); checked over an arcade run (desert, city, China, ice, Osaka) with KOs from player 2's health capped.
- Readable rewrites (2026-11-05, docs/READABLE.md, games/cvs2/src/round.cpp and guard.cpp): the round's step dispatcher
  RoundStep (0x0C0559C8), the clock and knock-out test RoundClock (0x0C056BA0), and the guard test WantsToGuard (the
  game has it twice, byte for byte: 0x0C06DA10, the one most states call, and 0x0C06DAEC), as C++ in the game's code's
  place. Checked against the game's code at every call: no differences over the recipe, a random training session
  (5,539 steps, 6,572 clock frames), a knock-out (player 2's health poked below 0), a time-up (the seconds poked to 0)
  and fights with the dummy guarding against random attacks (about 1,600 guard tests a run). Frame hashes the same as
  main's (tools/check_rewrites.sh). The fight step itself (0x0C055F84) was written and checked but is not used: its
  calls carry the frame's work for the characters, which the board's stops always fall in (docs/READABLE.md).
- Dummy guards (training page, 2026-11-05): the dummy holds back, standing or crouching, only while the game's own
  guard test finds something of player 1's near enough to guard against (`SomethingToGuard`, guard.cpp), or only from
  a combo's first hit until a second passes with nothing coming. Seen: the dummy went into guarding 28 times against
  random attacks (22 with the Dummy row's plain Guard, which walks back all the while). Since 2026-11-05 also high or
  low as each attack needs (two more choices): crouching unless player 1's attack has to be guarded standing, from byte
  0x15 of its attack row (cvs2.h), looked for in the animation frames ahead since an attack can land on the frame its
  box comes out. Seen headless from a fight state: a crouching heavy kick hit the dummy guarding standing and was
  guarded with the new choice; crouching LK and LP guarded crouching, standing HP standing. The jump-ins tried missed,
  so an overhead was not seen landing either way.
- Frame meter and dummy reversal (training page, 2026-11-05; runtime/training.h): the meter marks each side's frames
  over the last exchange (free, startup, attack box out from the animation frame's byte 9, recovery, hit or guard
  stun); the reversal presses a jump or one of four buttons for three frames as the dummy's stun ends (seen: the dummy
  attacked out of guard stun against random attacks). The meter's text was not looked at on screen (the headless
  runner's pictures leave the HUD out).
- Dummy gets up (2026-11-05): as it falls, with a safe fall, or at random: both punches pressed on the frames it lands
  from a knock-down (the record's +0x007 phase 2; cvs2.h). Seen headless: a crouching heavy kick's knock-down (K
  groove), the dummy free 76 frames after the hit without the row, safe-falling and free 15 to 16 frames sooner with
  it; over a random session (seed 31, 14,000 frames) at random it safe-fell 11 times in 49 landings (none in 45 with
  the row off). Seen with K only; the sources give the safe fall to C, A, P and K.
- Nobody has played it by hand or listened to it yet.

- Online play with rollback (2026-11-11, port/netplay.h): 3000 frames rolled back 8 frames after every frame: every
  hash a plain run's. Two headless copies over localhost (30 ms lag, 15 ms jitter, 3% loss): 4,000 frames, 305
  rollbacks, the two sides' hashes the same. Not played by people, on two machines or over the internet yet.
- Dummy's Action row, CPU (2026-11-11): the computer plays player 2 (its record's +0x54D, cleared again when another
  choice is made); CPU difficulty holds the board's difficulty setting and the level the game takes from it (cvs2.h).
  Checked from a training fight state, player 1 standing, 2,700 frames each: hit 15 times at difficulty 1, 23 at 8;
  none after the row went back to Off.

- 2026-11-12, training overlay as cps2recomp's (branch training-overlay): graphical frame meter, frame data with active
  and recovery, the advantage on guard. Guard stun found: a guarded standing HP (Ryu on Kyo, training fight) froze both
  sides 14 frames from contact (frame 86; health +0x09 counting down, the defender's state byte 0 through it), then the
  defender's state byte (record +0x006) was 1 for 17 frames (99-115) and 0 from 116; Kyo's LP pressed on 115 started
  (state 5) on 117, on 116 on 118, on 114 or earlier not at all. So 116 is the first free frame: stun = state 1, the
  freeze, and the frame after it. Shown: -6 on guard, startup 3, active 7, recovery 18 (freeze frames not counted).
  Guards "All" crouched for that HP (guard bits 00, either way) and was hit; standing guarded it: All now crouches only
  for an attack with bit 0 (low).

- Unlock everything (Cheats page, 2026-11-12): the arcade game has four characters off its grid, whole and playable
  (cvs2.h, kHiddenOf): Evil Ryu and Orochi Iori, which it never offers, and its bosses Shin Akuma and God Rugal. A
  team's place chosen on Ryu, Iori, Akuma or Rugal with Start held (or held in the half second before) takes the hidden
  one, written into the team (each side's record, player 1 at 0x0C241D80) once the player's team is chosen; written as
  each place was chosen, the cursor's next place went wrong. Checked headless: Evil Ryu chosen so and fought; Orochi
  Iori, Shin Akuma and Ultimate Rugal put in the team and fought; 3000 frames with the cheat
  off the same as main's. Not checked: player 2's choosing (its team is kSideStride on, found from a two-player game).
- Widescreen's edges (2026-11-12, Steam Machine play: black where the sky should be at Nairobi's left, and at
  its right at the stage's right end; Kinderdijk's foreground; London): a side is now cut wherever the stage ends in
  any row, not only where it had ended in all but a twentieth (docs/VIDEO.md, "Where the stage ends").
  `tools/check_wide_edges.sh` (fights on all eleven stages, both corners): with the old rule, Nairobi, Kinderdijk and London left
  800 to 1,700 frames with up to 22,207 pixels a side uncovered; now every stage passes (the longest stretch over
  100 pixels: 4 frames, a lightning flash on the rooftop).

## Model viewer (2026-12-25)

Alternative modes, Model viewer (runtime/model.h; the facts in src/model_engine.h, both discs). All 48 characters (the
four hidden ones too) on the eleven stages or a plain colour. The animations are the record's four lists (A to D,
pl_char_set's numbers), each entry a row of 20-byte frames; how they were found is at the top of model_engine.h. Entries
that are not animations are left out by their frames (Vega's D36 to D41, drawn, took the game into nothing). Only the
point character is shown: the whole team is made the one chosen, and player 2 is kept 32 to the right with no boxes, so
the camera is on the character, and is left out of the picture by its colour sets. The stage is what is behind depth
0.009 (by a polygon's furthest corner: a sky reaches behind the camera) and what else is not in the panel's textures
(Shanghai has things in front of the fighters).

## Facts found

- From the decompilation's structures (2026-12-16; gibletto/cvs2-naomi-dc's include/pl_work.h, system.h, scr.h, read for
  names and facts only): cvs2.h, guard.cpp and round.cpp now give each record field its name (PLAYER_WORK, SYSTEM_WORK,
  CAM_WORK), and the names put three of our guesses right. The record's +0x19A, read as "the computer plays this side",
  is blade_use (a fighter whose attacks cut): Player 2 joins tapped Start only against such a fighter. It now reads
  +0x54D (pl_enemy_flag; in a one-player game player 2's 1, player 1's 0, +0x19A 0 on both), and player 2 joined a
  one-player game (both sides in, the select screen up) where it did not before. The match record's +0x13E is "no
  fighting" (game_demo_flag), set by a knock-out and before the call to fight, not "ended by a knock-out"; +0x11C is
  the round's finish (akebono_timer). The guard test's three "cannot guard" bytes are a guard break's frames, an
  Original Combo and being in the air, and its fourth is the computer's side (it guards by its own routines). Also
  there, not used yet: the system work's per-side gauge and vitality settings (super_type, life_type), which the US
  program keeps from the Dreamcast's training as it does the guard setting.
- Hit boxes with the picture they belong to (2026-12-21, runtime/shown_boxes.h): they were two frames ahead of it (a player
  moved in memory: the boxes at once, the picture two frames on; now both together, on the second disc too).
- Hit boxes placed by the game's camera (2026-12-16): as the game places its sprites (spr_pos_get), each point at
  (1.625 x, 2 y) seen through cam_w[0] (cvs2.h kCamera; 0x0C224F88 on the Japanese disc, whose camera is 718.74 away at
  48 degrees, the US 812.36 at 43: one unit a pixel either way). Before, an estimate: right on the ground in the
  middle, 7% too tall, narrow at the edges, up to 30 pixels high in a jump (the camera rises with one). What the
  characters throw now also shows the box two thrown things meet by (its head box, pshl_pshl_check), green. Seen in
  pictures with NAOMICOMP_DRAW_BOXES=1 on both discs, a jump among them; check_rewrites the same.

- Board page (2026-11-26): the test menu's GAME CONFIGURATION from the decompiled test program (its names, ranges and
  the US board's defaults), each "As the board is set" or chosen, written into the system work the game reads them
  from (cvs2.h); the settings memory and the test menu keep the board's own. Online play takes the host's (like the
  Game page). Checked headless: a crouching LK took 200 as the board is set, 160 at Low and 280 at Highest (x0.8, x1.4).
  Not checked: game speed (taken as a game starts), timer speed, continue, join-in, event, battle type in a real game.

- From the decompilation (2026-11-26; gibletto/cvs2-naomi-dc, tools/sym.py): the US arcade program keeps the
  Dreamcast training's dummy settings in the system work (the match record, Sys) and its hit code obeys them (cvs2.h).
  The Guards row now uses them: All (2), At random (3), Parry and Parry at random (4, 5: P groove), Just Defend and at
  random (6, 7: K groove), Never (13: not even holding back; the computer too). The game's "after a hit" (1) never
  lasts on the arcade (its hit code clears the second each frame), so After a hit switches its All on for a second
  after the dummy is hit or guards. Standing and Crouching still hold the stick (guard.cpp). Checked headless (Ryu C
  against Kyo, 40 crouching LKs, each walked in): Off hit 39 times; All guarded 39 (the first, before the guard came
  up, hit); After a hit 1 hit, 39 guarded; At random 23 hit, 17 guarded; Never with the dummy holding down-back hit 39
  (Off with it: 39 guarded); Parry (Kyo P, random attacks) 28 parries, 3 hits; Just Defend (Kyo K) 20 of 20, none with
  it off; Just Defend in P groove nothing.
- Gets up: the safe fall is the A, N and K grooves' (the decompilation's pl_groove_set; the note above that the sources
  give it to C, A, P and K was wrong); C, P and S have the delayed rise instead (two punches held as the bounce lands:
  15 more frames lying), now a choice of the row. Ryu's crouching HK, 20 knock-downs each: Kyo A groove free after 64
  frames, 48 to 50 with Safe fall; Kyo P 64, 76 with Delayed rise.
- Hit boxes: the yellow box is where a character can be thrown (the frame's catch box, from the push boxes' table).
  Stun and guard (training page): each side's stun to its dizzy and its guard gauge to the break, under its bar; seen
  in the HUD's lines (NAOMICOMP_PRINT_HUD): 2 stun a crouching LK, Kyo P's guard 38 falling 6 to 7 a guarded HP to
  BROKEN.


- Names (2026-11-25): `tools/symbols.sh cvs2` fetches the decompilation's routine names for our addresses;
  `tools/sym.py cvs2 ADDRESS|PATTERN` (docs/READABLE.md, "Names from the decompilations").

- The graphics library's calls (level 2, docs/VIDEO.md): the fighters are NLSPRITE quads the game works out (from
  0x0C033990, 0x0C033B9E, 0x0C033D44); the HUD's text quads come from 0x0C02EBE0; the model walker 0x0C030458 (r5 a
  layer, kept in the first byte of its stack) draws layer 7 (the stage), 5 (the HUD's top), 6 (its bottom), 9 (the
  diamond wipe between screens). NL's model entries 0x0C1300F0, 0x0C130110, 0x0C130A50, 0x0C130AB0 are model draws too
  (the last two not in MvC2's build).

- The set: `cvs2/gdl-0008.chd` (CHD v5: cdlz, cdzl and cdfl hunks; even data hunks may be FLAC-coded) and the DIMM
  board's security PIC `317-5078-com.pic` in the zip.
- The PIC gives the name of the file to load from the disc and the DES key (bytes at 0x780 + 2i, and 0x7A0). The key
  is worked out at load and never stored.
- Disc: track 3 (the high-density area) starts at LBA 45000 and overlaps where the low-density area's numbering would
  run on, so sectors are looked up from the last track back. The ISO 9660 PVD is at LBA 45016. In the CHD each track's
  frames are padded to a multiple of 4; PAD is the gap after a track on the disc.
- The DIMM board serves the deciphered game through the cart's PIO/DMA registers (0x5F7000), addresses masked to the
  DIMM's size.
- Credits: one byte at 0x0C2945AC (games/cvs2/src/cvs2.h).
- Health: 16 bits per side, now / shown / most at +0 / +2 / +4; player 1's at 0x0C2419A8, player 2's 0x5CC later
  (cvs2.h). The most depends on the team's ratio (11520, 14400, 14800 seen).
- A seconds counter 99 → down at 0x0C2259C4 (about one a 54 frames; a copy at 0x0C22EF5C), in the object pool
  0x0C226000-0x0C236000 (records 0x144 apart); not yet tied to the big number shown at the top, which falls ~1 every
  5 frames. The real clock is in the match record (cvs2.h kMatchPointer): seconds at +0x10C, frames at +0x10E; the
  display shows seconds and a tenths digit.
- Player record (from the health): +0x40 being hit (1 until the character can act), +0x09 hit freeze countdown, +0x72
  facing (1 right). Scene byte 0x0C2076D8: 3 selects and attract, 1 from a match's first fight on.
- Frame data by the fight's frames (2026-12-26). The board's game speed runs the fight twice in a frame now and then (every
  fourth at the setting it comes with; cvs2.h, kFightStepRoutine), so the counts taken once a frame came out short and changed
  by one with the frame of the press: Ryu's standing LP read 2 or 3 / 3 or 4 / 4 and reads 3 / 4 / 6 now, the same at four
  offsets and with the speed-up off. Then the end of a move: after it the character is a frame in its stance (state 0) that takes
  a press but starts nothing, the attack coming on the next. Measured with the speed-up off by pressing LP on each frame in
  turn, both sides: Sagat's crouching HP, attacking to 4742, his next attack 4744, Kyo's 4746, so +2 (it said +3); Geese's
  standing HP guarded, -9; Tiger Shot at a distance, +6; what is shown was what was measured in each. A held jump waits
  that frame as well. After a jumping HP that lands it was one frame more (the landing), which is not counted. Frame hashes the
  same with the counting and without it, over 599 frames of random play.
- Groove gauge: +0x9E in the player record (16 bits), groove +0xA5 (C A P S N K = 0-5). The routine that adds to it
  (0x0C0647C0) stops each groove at its top: C 168 (3 levels of 56), A 144, P 192, S 100, N 216, K 72. Infinite meter
  holds each side there; seen on screen for C (level 3, full) and K (rage full) only. (Its own record base is the
  health - 0x148; the gauge is at +0x1E6 and the groove at +0x1ED from there.)
- Frame data: the state byte (record +0x006, health - 0x142: 0 free, 1 hit stun, 5 attacking, 6 guarding, also
  before contact for proximity guard), the attacker's contact flag (health - 0x96: 255 from the frame an attack
  connects) and the being-hit flag (+0x40) give startup and the advantage on hit (Ryu's close LP: startup 2, +6 on
  hit). On block the end of guard stun is not pinned down: the defender holding back stays in state 6 well past it,
  +0xB5 comes back a frame after the defender could act, and a mashing defender acted 2 frames after contact with
  presses on odd frames but 5 with presses on even ones; holding up-back from contact, the jump began 3 frames after
  contact (7306 for contact at 7303) while the odd-frame mash acted at 7305. Nothing found in the record changes on the
  defender's first free frame. So guarded attacks show their startup only.
- Hit boxes: layout in cvs2.h (box test 0x0C0652C2, its caller 0x0C060BA4). The camera's left edge is the match
  record's +0x576; no vertical scroll found, the ground drawn at 202 of 224 (estimated from the picture: the boxes
  sit a few pixels high against the sprites).
- Hit boxes of what the characters throw (2026-11-10): the boxes were read from the two characters' records only. Each
  thing on the list at 0x0C241848 that the game tests against the other character (0x0C064FA8, cvs2.h) now has its
  attack box drawn, red. Seen headless: Ken's fireball with its box (10 x 10, at its front) over three pictures of its
  flight towards Zangief (none before). Not seen: other characters' projectiles, supers. A thing's own hurt box (what
  another fireball meets) is not drawn: that test is not read yet.
- The round (match record, cvs2.h): the step routines' table at 0x0C1996FC (0-3 the introduction, 4 the fight, 5
  on); in the fight the clock stands still with the time setting (+0x39) at 3, while +0x11C is set or either
  character's +0x1A8 is; it counts the frames of a second (+0x10E, set again from a table by +0x38) and the seconds
  (+0x10C); at 0, or a side's health below 0 (not at 0), the round is decided (+0x107), on time (+0x13B) or by a
  knock-out (+0x13E). Deciding moves the step to 5 and sets the round's end up (counts 300 and 1800 at +0x10, +0x12,
  the round's winner at +0x111; +0x106, read as the round's winner at first, is the MATCH's winners, a bit a side, set
  only once a team is out: cvs2.h kMatchWon, for online sets).
- Guarding: a character's free states ask 0x0C06DA10 (or its copy 0x0C06DAEC) each frame and go into state 6
  (0x0C06DBC8) when it says so: not while its +0x1A6, +0x15E, +0x54D or +0x15B are set or the match's per-side byte
  +0x12E is 13; holding back (+0x504 bit 3; each side's frames held back counted to 40 at 0x0C25E042); and something
  of the other side's near: on the list at 0x0C241848 (each next at +12) an active (+2) thing of kind 1 (+0), not
  spent (+0x150), of the other side (+0xB1), its animation frame's (+0xBC) attack box (byte 9) out; or the other
  character (+0x3B4) attacking (+0x1B3) with its move frame's (+0x3A8) byte 3 not negative.
- Player 2 joins (training): taps player 2's Start while the computer holds that side (CvS2: record +0x19A); Tab or the menu's Control
  player 2 lets one player choose the other team. Checked: joined, team chosen, dummy crouching.
- Training mode (2026-11-05): the in-game menu's first row, Training mode, then Start: the board is reset and driven
  unseen (credits kept, player 1's Start until the match record's +0x2C (0x0C2258E4) has bit 0, then player 2's) to
  Groove Select (0x0C255930 = 2; about 1,500 frames after the reset). On each choice screen (2 Groove Select, 7 Player
  Select, 10 Ratio Adjustment) player 1 chooses, and once its step byte (0x0C255934) says done (3, 11, 4) its controls
  work player 2 until player 2's (0x0C255935) does. Health and the clock always held in the session. The round is kept
  when the match record's +4 becomes 4 (the players get their controls) for Start over: middle, either corner, sides
  swapped or not (x at the record's +0x3E; the camera's middle, left and right at the match record's +0x52E, +0x576,
  +0x578; a character stands at most 352 out, the camera's left edge -384 to 0). Stage: the match record's +0x5D8
  (0x0C225E90), set as the order screen ends; the session keeps it at the one chosen until the round is fought. 0
  Aomori, 1 Shanghai, 2 Nairobi, 3 Kinderdijk, 4 London, 5 Barentsburg, 6 New York, 7 Osaka (stadium), 8 a rooftop in
  the rain, 9 a city in flames (both named Osaka on the Next Stage screen), 10 the blue grid; 11 and up hang. Checked
  with the game program, hidden window: menu, the way there, every screen chosen with player 1's controls, the fight in
  London with the dummy and the readouts, Start over in the right corner and the left corner swapped.
- Training brought level with cps2recomp's (2026-12-20, runtime/dummy.h, docs/TRAINING.md). Checked headless from three fights (Ken and
  Zangief, Iori and Terry, and a third): each Guards choice, parry and Just Defend where the groove has them; guard cancel attack
  (not in K groove) and roll; throw techs; safe fall; counter hits (410 becomes 492, hook at 0x0C06181C); the guard
  gauge held. Dizzy (stun set near its end in RAM): swaying 144 frames on its own, 43 mashing. With the features off, 7,000 frames of random
  play hash the same as before.
