# Guilty Gear XX Accent Core (NAOMI GD-ROM, set ggxxac): progress

## State (2026-11-10)

- Boots in C++ (no BIOS) through the GD-ROM DIMM board as Guilty Gear XX does: the warning, the logos, the title, the
  character select and fights (against the computer, and two players). Japan's version (GDL-0041).
- Picture: level 1 taken at the board (`video_source = board`), as Guilty Gear XX's.
- Features: Guilty Gear XX's, from the same source. The game is XX's engine built again, so games/ggxx/src/engine.h
  (the features) and wide_stage.h (the stage past the board's edges) are written against a set of names, and each
  game's game.cpp and wide.cpp name their own facts (ggxx.h, ggxxac.h) and include them. What differs is in the two
  headers: every address, the sizes of a side's record (0x128 here, 0xD4 in XX) and of a character's object (0x118,
  0x100), 0x14 more bytes before the tension in the record, the select screen's countdown (in the select screen's
  own memory here, through a pointer), the stage's width (76000 here), a third camera copy XX has, and the
  first-start prompts (XX's two; none here).
- Free play (Enhanced): the credits kept at 9. Seen: CREDIT(S) 9 with no coin in, and Start beginning a game.
- The first start: nothing to answer. This version makes XX's two checks and writes its defaults at once where they
  fail, with no screen (read in its start-up, 0x0C0299E4; a new board run with no presses goes to the warning and the
  logos).
- Training mode: the session (the board driven to the select screen with both players in, the countdown held: 30
  still on the screen 2,300 frames later; player 1's controls choose, then player 2's), health and the clock held,
  infinite tension, the input display, damage and combos, frame data and the frame meter with its active frames, hit
  boxes, the dummy on its own page (stick; guards when attacked, crouching, or after the first hit; record and
  replay; reversal; recovers in the air), Start over in the middle or a corner, sides swapped or not. Seen headless
  only (pictures, and the readouts' text printed with NAOMICOMP_PRINT_HUD=1), Sol against Ky on Ky's stage: Sol's
  Heavy slash reads startup 12, -8 on hit, -9 on block, 41 damage, with its attack boxes along the blade and the
  meter's s / A / r; the tension gauges full with the row; the dummy guarded with "when attacked" and punched 2
  frames after its guard stun with the reversal; jumping, hit in the air, it recovered (the game's RECOVERY on
  screen); a guard in the air counted as stun; Heavy slash and Kick recorded as the dummy and played back; Start
  over in the left corner, the right with sides swapped, and the middle. Against the computer's Dizzy on her stage:
  boxes and damage.
- Widescreen (game.cfg's video_wide_* keys, games/ggxxac/src/wide.cpp): fights in 16:9, the stage's pieces drawn
  past the board's edges by XX's hook on this build's routine (0x0C04612E, word for word XX's). Level 2 is the same
  three quad routines (0x0C0DBF90, 0x0C0DC0B0, 0x0C0DC1F0; the first bytes' CRCs are XX's): 10,059 calls over 43
  renders of a fight checked against level 1, none differing. The HUD is laid out differently from XX's: its frame
  (the bars' slots, the rings round the portraits by the clock, the clock's housing) is one quad across all 640
  columns, so with "HUD at the edges" the top of the HUD stays whole in the middle and only the text (depth 2) and
  the tension gauges (60 to 70) go to the edges. Seen in software: a fight on Ky's stage both ways and on Dizzy's with the HUD at the edges,
  the select screen pillarboxed, a challenger's arrival (HERE COMES DAREDEVIL) and the select screen after it.
- Not there, as in XX: a Stage row (not looked for here; XX fights on player 2's character's stage), getting up
  from the ground as a dummy choice.
- Not seen: characters other than Sol, Ky and Dizzy (the states' numbers, the boxes' layout and the stage's width
  are taken to be the same for all; the select's cursor did not take the test's stick presses, as in XX), the GPU
  renderer, the game program (everything was run headless). Nobody has played it by hand yet.

Recipe: `--coin 1300 --coin 1350 --press 1900:10:8000 --press 2100:10:8000 --press 2400:6:0200` (boot, coins, a Start
that wakes the title and one that starts, Sol chosen; the fight with Dizzy from about frame 4190). A second player:
`--press 2300:10:8000:2` and `--press 2700:6:0200:2` (the fight with Ky from about frame 4150).

- Online play with rollback (2026-11-11, port/netplay.h): 3000 frames rolled back 8 frames after every frame: every
  hash a plain run's (with the sound driver's time kept, as for Guilty Gear XX). Two headless copies over localhost
  (30 ms lag, 15 ms jitter, 3% loss): 4,000 frames, 296 rollbacks, the two sides' hashes the same. Not played by
  people, on two machines or over the internet yet.
- Online sets (2026-12-06): Guilty Gear XX's (its src/engine.h: the loser's side let go). Seed 5 of a two-player random
  run: player 2 won 2-0, the last round on time; player 1's side let go 14,494, the frame counted.
- Dummy's Action row, CPU (2026-11-11; XX's engine.h): record +0x2D as in XX. Checked from a training fight state:
  the computer's Ky won a round off player 1's standing Sol (11 hits in 2,700 frames), set again for the next round,
  none after Off. No CPU difficulty row yet (as XX).

- 2026-11-12, training overlay as cps2recomp's (branch training-overlay, the engine shared with Accent Core): graphical
  frame meter, frame data with active and recovery, the input display without "5", Record and Replay exclusive, Guards
  Standing / Crouching / After a hit. The hit's freeze is not known here, so a move's active frames include it.
  Choosing player 2 in a training session checked headless in both games (2026-11-12): after player 1 chose, 8-frame
  stick holds on player 1's controls moved player 2's cursor (XX: Ky to May; AC: to Testament from ~120 frames after),
  and a button chose it (side-chosen bytes 01 01). Stick taps of 4 frames moved neither side's cursor.

- Unlockables (2026-11-12): none in this arcade game: its select screen offers all its characters from the first credit,
  none locked (Justice and Kliff, unlocked in the console versions, are not in it). So no Unlock everything row.
- Widescreen's edges (2026-11-12): as Guilty Gear XX (its notes): two frame buffers in turn, the stage's wide pieces in
  one. `tools/check_wide_edges.sh` GAME=ggxxac (player 2's cursor 0-19 steps): before, up to 10,833 pixels a side for
  639 frames; after, every opponent passes (HEAVEN OR HELL: 14 frames before the bars follow).

## The model viewer (games/ggxx/src/viewer.h, shared with XX; the facts in src/ggxxac.h)

- Animations are actions' scripts, frames their sprite instructions, as in XX (games/ggxx/PROGRESS.md). Accent Core has a
  second instruction that shows a sprite, 97 (twelve bytes); the interpreter is 0x0C063760, its lengths at 0x0C11CB20.
- The select screen's cursor is free: the game reads the character each frame from where it is, so the viewer moves the
  cursor to the middle of the character's hexagon (from the screen's own map, looked up at 0x0C0CAE4A).
- The twenty-three characters and the fourteen stages (player 2's character) by a fight from each of 24 pairings.
- The second player, the camera and the depths as in XX; the tension and character gauges are at 57 to 70, part of Order-Sol's at 85.

## Facts found

games/ggxxac/src/ggxxac.h has each with how it was found. The method: both games' RAM dumped in a fight; a routine
of XX's is found here by its instruction words with the literal loads' and branches' displacements left out (24 words
of each named routine matched in one place only), and a global of XX's by the code that loads its address, matched the
same way, the literal read at the same place here (the round's phase: 33 of XX's loads agree). Then each was checked
in a running game.

- XX's routines here: the settings check 0x0C029AFA and the records check 0x0C02A270 (XX 0x0C021BAA, 0x0C022104);
  the stage piece test 0x0C04612E with its vertical test 0x0C046098 and its 640.0 at 0x0C0461C0; the stage piece
  loop 0x0C04664C with its three calls returning to 0x0C046686, 0x0C046696 and 0x0C0466A0; the hit test 0x0C04F31C
  (the list's walker 0x0C04EC12, the overlap 0x0C04F134); the file loader 0x0C045148; the quad routines above.
- Globals: credits 0x0C1DC4D0; who plays each side 0x0C1CED8E / 8F; chosen 0x0C1CED8A / 8B; the characters
  0x0C1CED48 (Sol 1, Ky 2, Dizzy 16); the round's phase 0x0C1CC984; the clock 0x0C1CD364; the stage camera
  0x0C1D446C; the camera 0x0C1D45D4 on (XX's structure); the players' input records 0x0C1D5F48 and 0x0C1D5F5C.
- The select screen's countdown: 32 bits at +12 of the select screen's memory, whose address is at 0x0C181FF4 from
  the first select screen on (0x0C1D64F8 points at it too, but only once the title has been shown: a session's
  start never shows it).
- A side's record at 0x0C1D47A8 + 0x128 x side (health +0x14, tension +0x94, frames in a combo +0x9E, being hit
  +0xA6, +4 the other side's object); a character's object at 0x0D688028 + 0x118 x side, the fields used where XX
  has them.
- States: as XX's for standing, crouching, walking, jumps, attacks and the three guards (54, 58, 60); the hit
  states have other numbers (39 standing, 45 crouching), which nothing uses.
- The walls are at 74000 (both players walked left: the camera's middle stops at -44000 with the view 64000 wide).
- Buttons: 1 Kick, 2 Slash, 3 Heavy slash, 4 Punch, 5 Dust, as XX's (each pressed in a fight; the sixth showed
  nothing).
- The HUD's depths in a fight: text 2; the tension gauges 60, 64 and 70; the fighters 180 to 197; the round marks
  259; the clock's digits 265; the BURST marks 269 and 270; the bars 270 to 277; the frame 280 (one quad, 0 to 640
  by 1 to 89); the portraits and the clock's face 281; the stage 490 to 580.

## Next

1. Widescreen: the bars to the edges. The frame is one quad, so it has to be cut in three (the bars' slots each
   side, the clock and portraits in the middle), which the wide picture's shifts cannot do yet (they move or stretch
   whole pieces).
2. Other characters and stages looked at; a Stage row (where the stage is read at the load).
3. The translation's coverage (tools/explore.sh), then the checks.
