# Guilty Gear XX (NAOMI GD-ROM, set ggxx): progress

## State (2026-11-10)

- Boots in C++ (no BIOS) through the GD-ROM DIMM board as CvS2 does: the Sammy logo, the opening movie, the title,
  the character select and fights (against the computer, and two players). In the collection (Naomicomp.app).
- CPU: translated SH-4, recorded over the recipe below and explored (tools/explore.sh).
- Picture: level 1 (docs/VIDEO.md) taken at the board (`video_source = board`), the PowerVR model out of the default
  path as for the other games: the game's graphics library is not the Capcom games' Kamui2 build (none of their
  `video_*` routines is in it, and it writes the PVR's registers in line), so the frame is taken from the register
  writes, the TA's stream and video memory as they reach the board. The shadow finds no difference from the model over
  the recipe. Drawn by the GPU renderer at 1-4x or in software. No level 2 (its draw calls are not NL's).
- Save states: the round trip is the same after loading, in the fight (2900 to 3200) and on the select screen (1100
  to 1500).
- Sound: native since 2026-11-10. The game's ARM7 driver is Sega AM2's "AICAsoundDrv000927/Ver1.78h" (CvS2's is
  1.78f). The two programs laid side by side instruction by instruction: 1.78h is 1.78f with everything from 0x125C
  on 12 bytes lower and one change, in the bank task: it takes in only the slots whose bank changed and goes on
  comparing (1.78f takes in every slot from the first that changed), and sets the memory's layout again each time it
  runs. A third AicaDriver::Version with the addresses moved and that task (machine/aica_driver_layout.h). Beside the
  ARM (NAOMICOMP_SOUND_SHADOW=1): the recipe's 1,250,111 pieces of work and 700,486 register writes, none differ; a
  12,000-frame random two-player game, none reported. In its place the recorded sound is the ARM's to 0.012 dB over
  the recipe. Nobody has listened yet.
- CPU coverage after one round of tools/explore.sh (three seeds of games against the computer and of two-player games
  at random, the attract loop, the recipe, the test menu): 11,825 more blocks translated; the recipe's 3,200 frames
  then run with none interpreted and tools/check.sh passes.
  A second round (six more seeds) added 1,322; a held-out 15,000-frame random game against the computer (seed 77)
  then ran 7 blocks of 7.4 billion interpreted.
- Features: free play (Enhanced). Save states, remapping and Resolution are the toolkit's. Widescreen is on (below).
- Widescreen (2026-11-10; game.cfg's video_wide_* keys, games/ggxx/src/wide.cpp, docs/VIDEO.md): fights in 16:9. The
  game left out stage pieces past the board's 640 columns (the test at 0x0C03A78A): while the wide picture is on its
  bounds are the wide picture's. Level 2 is the library's three quad routines (0x0C0A9B70, 0x0C0A9C90, 0x0C0A9DD0:
  everything the game draws; 10,189 calls over 41 renders checked against level 1, none differing). A fight is a
  frame with the stage's pieces drawn; the HUD is told by its quads' depth (text 2, tension 50 and 60, bars and clock
  258 to 280; fighters 180 to 222, stage 400 to 700), the small pictures at the bars' ends by their size and place,
  a challenger's announcement (depth 3, and tall quads at 2) goes across the wide picture. Seen in software over a
  16,000-frame random game (Venom's stage and the castle, the challenger screen, select pillarboxed) with the HUD at
  the edges, and on the GPU at 2x (1708 x 960) on May's ship. CvS2's wide picture is byte for byte as before.
- Training mode (2026-11-10): the in-game menu's Training mode page, then Start: the board is reset and driven unseen
  (credits kept, player 1's Start until its side is a player's, then player 2's, who joins on the select screen) to
  the character select with both in; player 1's controls choose its character, then player 2's; the select's
  countdown is held. In the fight: health and the clock held, infinite tension, the input display, damage and combos,
  frame data (startup and the advantage on hit or block) and the frame meter (attacks shown as startup throughout:
  when an attack's box is out is not known), the dummy (its stick; guarding only while player 1 attacks, standing or
  crouching, or from a combo's first hit; record and replay; a reversal as its stun ends), Start over in the middle or
  a corner, sides swapped or not. Seen headless only (the session's pictures, and the readouts' text printed with
  NAOMICOMP_PRINT_HUD=1), Sol against Ky on the castle stage: Sol's standing Punch reads startup 5, +1 on hit, 0 on
  block, 10 damage; the dummy guarded with the row on, took two hits then guarded with "after the first hit", attacked
  out of guard stun with the reversal; all six Start over places. Not seen: other characters and stages (the states'
  numbers and the stage's width are taken to be the same for all), air guard (its state's number is not known, so a
  guard in the air does not count as stun), the readouts on screen in the game program.
- Training, more (2026-11-10, later): hit boxes (hurt blue, attack red: the character object's box list, read from
  the game's hit test) and with them the frame meter's active frames; air guard counts as stun (state 60); the dummy
  recovers in the air as chosen (falls, recovers where it is, backwards or forwards: Punch pressed two frames in four
  while it is hit off the ground). Seen headless (NAOMICOMP_DRAW_BOXES=1 outlines the boxes in the shots; the readouts
  printed): the boxes on Sol, Ky, Slayer and May, Sol's Heavy slash's three attack boxes out along the blade; the
  meter's s / A / r for it (startup 12, -8 on hit; the A's include the hit's freeze); Ky hit in a jump recovering at
  the same frame the three ways and ending apart (x 324, 354 away, 214 towards); record and replay (Heavy slash and
  Kick recorded as the dummy, played back twice a second apart); the input display's lines (frames held, the stick's
  number, the button's name); against Slayer on his stage and May on her ship: damage (Heavy slash 38 on Slayer, 41 on
  Ky), tension full with the row, Start over in the right corner on May's ship. Player 1 was Sol in everything seen
  (the select's cursor did not take the test's presses for player 1).
- Hit boxes with the picture they belong to (2026-12-21, runtime/shown_boxes.h): they were two frames ahead of it (a player
  moved in memory: the boxes at once, the picture two frames on; now both together, in Accent Core too).
- Hit boxes of what the characters throw (2026-11-10): the boxes were read from the two characters' objects only. The
  hit test also goes through 32 more objects (ggxx.h: the array, the one more box an object can name at +0x4C, the
  boxes' scale), so their boxes are drawn too. Seen headless: Ky's Stun Edge with its attack box at the bolt's head,
  flying with it (none before). Not seen: Sol's Gun Flame, the other characters' projectiles, a scaled box other than
  at 1.
- The sources are shared with Accent Core (games/ggxxac) since 2026-11-10: src/engine.h is the features and
  src/wide_stage.h the stage past the board's edges, written against the names ggxx.h and ggxxac.h both give;
  game.cpp and wide.cpp name this game's and include them. Seen after the change: the readouts and boxes in a fight
  (Heavy slash startup 12, -8 on hit), the wide picture on May's ship, a session's start to the select screen.
- Not there: a Stage row (ggxx.h: no stage of its own was found; the fight is on player 2's character's stage, and
  setting that character after the choice leaves a black screen), "player 2 joins" outside a session (does not
  apply as in CvS2: a second Start in a game against the computer is the game's own challenger, which goes back to
  the select screen), getting up from the ground as a dummy choice (not looked for).
- Nobody has played it by hand yet.

Recipe: `--coin 900 --coin 950 --press 1000:10:8000` and `--press F:6:0200` every 200 frames from 1300 to 2300 (boot,
coins, Start, Sol chosen, the fight with May from about frame 2800).

- Online play with rollback (2026-11-11, port/netplay.h): 3000 frames rolled back 8 frames after every frame: every
  hash a plain run's, once the sound driver's time is kept whether or not a driver runs (Aica::SerializeDriverTime: a
  state from before the C++ driver started, frames 128-131, left its time as later frames had it). Two headless copies
  over localhost (30 ms lag, 15 ms jitter, 3% loss): 4,000 frames, 288 rollbacks, the two sides' hashes the same. Not
  played by people, on two machines or over the internet yet.
- Online sets (2026-12-06, src/engine.h MatchResult): no count of the rounds won was found in RAM; the game lets the
  loser's side go (the side's vacant byte) once a two-player match is over, and that frame is the result. Seen with seeds
  5, 9, 11, 13 (player 2's) and 17 (player 1's), shots of the last rounds; the same code for Accent Core.
- Dummy's Action row, CPU (2026-11-11; engine.h, so Accent Core too): the computer plays player 2 (its record's +0x2D
  set to 2, as in a game against the computer; 0 again when another choice is made). Checked from a training fight
  state: player 1 hit 7 times in 2,700 frames, none after Off. No CPU difficulty row: the board's difficulty has not
  been found (the settings are packed bits in the I/O board's EEPROM, ggxx.h's 0x0C160E3C).

- 2026-11-12, training overlay as cps2recomp's (branch training-overlay, the engine shared with Accent Core): graphical
  frame meter, frame data with active and recovery, the input display without "5", Record and Replay exclusive, Guards
  Standing / Crouching / After a hit. The hit's freeze is not known here, so a move's active frames include it.
  Choosing player 2 in a training session checked headless in both games (2026-11-12): after player 1 chose, 8-frame
  stick holds on player 1's controls moved player 2's cursor (XX: Ky to May; AC: to Testament from ~120 frames after),
  and a button chose it (side-chosen bytes 01 01). Stick taps of 4 frames moved neither side's cursor.

- Unlockables (2026-11-12): none in this arcade game: its select screen offers 20 characters from the first credit,
  none locked (Justice and Kliff, unlocked in the console versions, are not in it). So no Unlock everything row.
- Widescreen's edges (2026-11-12, user: "same stage edge problem as CvS2"): the game draws each frame into one of two
  frame buffers in turn (0x00800000, 0x00C00000), and the stage's pieces past the board's edges come out in one only
  (on the castle stage the other ends 13 columns short at the left and 65 at the right); the bars took the most of
  the last 3 frames' reach and never came down, so every other frame showed the black. Now the middle of the last 5,
  and any row counts (docs/VIDEO.md). `tools/check_wide_edges.sh` GAME=ggxx (player 2's cursor 0-19 steps round the
  select screen: castle, Slayer's stage and the rest; both corners): before, up to 36,758 pixels a side for 320 frames;
  after, every opponent passes. HEAVEN OR HELL shows 6 to 17 frames of black beside the stage before the bars follow.

## The model viewer (games/ggxx/src/viewer.h, shared with Accent Core)

- An "animation" is an action's script and a "frame" one of its sprite instructions ([0][time][sprite]); the other
  instructions are stepped over by their lengths from the interpreter's table (0x0C0E4EF8; interpreter 0x0C05492E). The
  character object's +0xD0 is its table of actions, two lists of up to 256; 202 to 261 a character. Standing is put back
  by writing the standing script (or one made of the standing frame) where the object looks next.
- The twenty characters by the select screen's record (0x0C16801C + 60 a side, +32; its reader found by a write watch
  on the chosen characters). Stages are player 2's character; fourteen, by the training session's names.
- The second player is held far above the first (to one side the game brings it back to the picture's edge) and the
  camera set to follow player 1 alone (0x0C16601C, bits 0 and 2; with bit 0 only it zoomed out).
- The picture is told apart by depth: the fighters' sprites 180, shadows 190, the panel and words under 5, 49 to 61 and
  249 to 291. What a stage has in front of the fighters (10, 30, 100 to 120) stays.

## Facts found

- The set: MAME's `ggxx`, `ggxx/gdl-0011.chd` and the DIMM board's security PIC `317-5082-com.pic` in the zip. The PIC
  names the game's file and holds the DES key as CvS2's does; nothing in machine/chd, machine/gdrom or the loader had to
  change.
- A new board: the game's start-up (0x0C0219C0 on) checks its settings in the I/O board's EEPROM (0x0C021BAA) and its
  records in the backup RAM (0x0C022104), and where they are not its own shows "EEPROM ID or Version Err" /
  "BACKUPRAM ID Err ... Press Start Button key To Start Default Setting" and waits for a Start (either player's:
  the input records at 0x0C168838 and 0x0C16884C, +12 the buttons just pressed), then writes its defaults. The port
  answers both at once (games/ggxx/src/game.cpp: native calls where the two checks return, Game::onBoard).
- Video memory: the frame buffers are at 0x800000 and 0xC00000 of the 32-bit path (640 x 480, RGB565), which are the
  two banks of the 64-bit view's 0x800000-0x92C000; textures are loaded from 0x084800 up to there and from 0x92C000 on
  (all by channel-2 DMA from one bounce buffer in RAM, 0x0D509940, 308 loads up to the first select screen). The
  board's 32-bit mapping was wrong for this (machine/pvr.h Map32): the software renderer's pictures, written back as
  the frame buffer, landed in every other word of textures.
- The graphics library (addresses in this build; from NAOMICOMP_VIDEO_CENSUS over the recipe): PVR register writes
  from 0x0C0C6CC4 and 0x0C0C6182-0x0C0C62CA; the copy routine 0x0C0BD69E (to video memory through 0xA5000000, the
  32-bit path, and the 64-bit one); the channel-2 DMA start 0x0C0C452C (to the TA from 0x0C0B5A6C, to textures from
  0x0C0C6DB8); the polygon stream by store queue from 0x0C0A9BC2-0x0C0A9EBC and 0x0C0B5B66, 0x0C0B644A; the frame's
  wait around 0x0C0B5C58.
- Textures are unpacked by the game into the bounce buffer first (0x0C036B9C: a bit-stream decoder for 4-bit
  pictures with two-colour runs; 0x0C092300 clears the buffer).
- Credits: one byte at 0x0C16ED80 (ggxx.h). With credits in from power-on the opening movie plays on with PUSH START
  over it; the first Start goes to the title, the next starts the game (the game's own way: a coin goes to the title).
- Buttons (seen in the fight, Sol, one pressed at a time from a saved state): 1 (0x0200) Kick, 2 Slash, 3 Heavy
  slash, 4 Punch, 5 Dust, 6 nothing seen (the panel's K S HS over P D). Button 1 chooses on the select screen.

- Training facts (games/ggxx/src/ggxx.h has each with how it was found): who plays each side 0x0C160D92/93 (1 nobody
  or the computer); chosen on the select screen 0x0C160D8E/8F; the select's countdown 0x0C167ED4; the round's phase
  0x0C15D2FC (2: fought); the clock 0x0C15E610 in frames (5940); each side's record at 0x0C1661B0 + 0xD4 x side
  (health +0x14, tension +0x80 to 10000, being hit +0x92, +4 the other side's object); each character's object at
  0x0D688028 + 0x100 x side (x +0xA0 and y +0xA4 in hundredths of a pixel, state +0x0C, flags +0x2C, a health copy
  +0x12); the camera's middle 0x0C165FE4 / 0x0C165FF4 / 0x0C16604C, its left edge 0x0C16603C and the positions it
  follows 0x0C166020 / 24 (the game keeps the characters within 31800 of the view's middle; the wall is at 62199).

## Next

1. More rounds of tools/explore.sh as characters turn up interpreted.
2. The frame's wait loop in C++ (around 0x0C0B5C58), as Kamui's render-end wait is for the other games.
3. Training mode's rest: where the stage is read at the load (so a Stage row can be made), a character other than
   Sol as player 1, the readouts looked at in the game program.
4. Widescreen's rest: May's ship leaves a black part at the upper left (its far backdrop ends about 37 columns
   past the board's edge there); more stages and the round's announcements looked at by hand.

The model viewer: some of the actions are pictures of a playing card or a shape in one colour; the game draws them the same (four compared).
The character is drawn before the whole stage, so what a stage has in front of the fighters (the light in the ruins) is behind it.
