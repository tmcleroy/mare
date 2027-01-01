# Marvel vs. Capcom 2 (NAOMI, set mvsc2): progress

## State (2026-11-05)

- Plays from boot (the real NAOMI BIOS) through the intro, title, coin, character select into fights, at full speed
  (59.94 Hz) in the window with the GPU renderer at twice the board's resolution. App: Marvel vs. Capcom 2.app
  (launcher + game), installed in /Applications.
- CPU: translated SH-4 (44,958 blocks, each version of code loaded over other code kept: recorded through boot,
  attract, the test menu and, with tools/explore.sh, random training sessions, games against the computer and
  two-player games); anything not recorded runs on the interpreter a block at a time. Interpreted (2026-11-05): none
  over check.sh's 1,600 frames (was 25,463) and the checks' recipe (was 1.51M of 290M); 0.0025% over three held-out
  15,000-frame random games (was 1.85%: 101K of 4.09B blocks, from 75.8M), the code of characters no recording picked. tools/check.sh: translated and
  interpreted the same frame by frame (1,600 frames, and 4,000 of a random training session).
- Sound: the AICA's voices and DSP (caique-rtl's model, measured on a Dreamcast), music included (streamed from the cartridge by G1 DMA into sound RAM).
- Controls: keyboard and two gamepads, remappable in the launcher. In-game menu (recomp-common) with save states, speed,
  coin, test switch, reset. Features: free play (Enhanced), training's health refill, infinite time, infinite meter, input display (numpad notation, frame counts; facing from the character's +0x1D2) and the dummy
  (player 2's stick in fights: stand, crouch, jump, guard, crouch guard; the scene byte 0x0C2D9267 is 1 in a fight), and the damage readout (hits and combo totals; a
  combo lasts while the character's state byte +0x005 is 3, being hit), dummy record and replay, and frame data (startup and advantage from the move byte +0x1D0 and the stun
  bytes +0x005 = 3 / +0x006 = 1; Ruby Heart's st.LP startup 4, +4 on block, st.HP startup 7, -8 on block; checked by
  holding a direction through the move: the attacker's jump starts on the frame +0x1D0 clears (9028), the defender's
  on the frame +0x006 leaves 1 (9032; it reads 2 instead while the defender keeps holding guard, which is not stun).
  Mashed buttons act a frame later than that; what is counted now: "Frame data by the fight's frames" below), and hit boxes (hurt boxes blue, live attack boxes red; layout from
  the game's box test at 0x0C037F50, mvsc2.h).
- Hit boxes with the picture they belong to (2026-12-21, runtime/shown_boxes.h: they were two frames ahead of it), and the push boxes
  up from the feet, not down into the floor (their middles are heights: mvsc2.h). Seen headless walking, jumping, crouching, both sides.
- Hit boxes of things thrown and of assists (2026-11-10): the boxes were read from each side's character on the stage
  only, so fireballs, beams and assists had none. They are now drawn for everything on the two lists the game's hit
  test goes through (0x0C037822: the characters, assists and each thing thrown put themselves there every frame;
  mvsc2.h), a thing's attack box red until it has hit, its hurt boxes blue (things thrown hit each other). The box
  numbers are masked as the test masks them (their top bits are flags: a hurt box was read with them before). Seen
  headless (Cable against Cable, NAOMICOMP_DRAW_BOXES=1): the Viper Beam's boxes along the beam, Ruby Heart called as
  an assist with her hurt boxes and her water column's attack box, moving with them. Not seen: the box of Cable's
  gun shot (it had hit by the frame it was in the picture), a hyper combo's, a player's own look at it.
- Widescreen (the toolkit's `widescreen`, docs/VIDEO.md): fights in 16:9, the stage drawn past the board's edges (the
  game does not cull it there), the HUD moved to the edges (the model walker 0x0C025E4A's layers 11 and 6, the text from
  0x0C026C12) or kept in place; other screens pillarboxed. Seen in the Ruby Heart / Hayato fight on the clock tower
  stage, GPU and software renderer. The play is the board's (the fighters stay in the board's columns). Since
  2026-11-05 the announcements (READY, FIGHT, K.O., YOU WIN; layer 11 with the life bars) stay whole in the middle
  (`video_wide_centre`), and the picture stops where the stage does (black bars past it); checked over an arcade run
  (clock tower, cave, ship, snow, canyon, carnival, factory) with KOs from player 2's health capped.
- Readable rewrites (2026-11-05, docs/READABLE.md, games/mvsc2/src/round.cpp): the round's rules as C++ in the game's
  code's place: the step dispatcher RoundStep (0x0C03856C, in the fight only), the fight step RoundFighting
  (0x0C03876E), KnockedOut (0x0C0387D8) and TimeUp (0x0C038814). Checked against the game's code at every call
  (NAOMICOMP_REWRITE_CHECK=1): no differences over the recipe, a random training session (6,177 round steps, 18,613
  knock-out tests), a knock-out (player 2's three characters' health poked to 0) and time-ups (the clock poked to 1:
  a draw, and each side winning on health). Frame hashes the same as main's over the recipe and a random training
  session (tools/check_rewrites.sh).
- Frame data by the fight's frames, and the attack box by the game's own test (2026-12-26). Turbo runs the fight twice in every
  fourth frame (mvsc2.h, kFightStepRoutine): counted once a frame, moves came out short. The attack box was read from +0x140,
  which says something else (mvsc2.h, kFrameProgram): Ruby Heart's standing HP had 7 active frames and has 2, her crouching
  HK 9 and has 2, and her standing LK none, with no red box, and has 3. The hit boxes' red box follows the same test. After a
  move the character can jump or walk at once but attack only a frame later; after a guard the same goes for the one who
  guarded, and out of a hit both can be done at once. The figures go by who can attack first. Measured with
  the speed at normal by pressing an attack on each frame in turn (Ruby Heart's standing HP on Cable: her next 5051, his
  5046 after a hit and 5040 after a guard, so -5 and -11, as shown). Eight normals read the same whiffed, on a hit, guarded, at
  normal and at turbo. Published startups: docs/TRAINING.md. Counted from "FIGHT" on (the entrances showed as startup).
  Not checked: a guard in the air.
- Training rows added 2026-11-05 (runtime/training.h): Frame meter (startup, live attack box, recovery, stun),
  Dummy reversal (a jump or one of four buttons as the dummy's stun ends) and Dummy guards (holds back only while
  player 1's character is in a move, or only from a combo's first hit on; things thrown are not seen, the game's own
  guard test not being read yet). Seen headless: with the reversal on Heavy punch the dummy started a move as its
  stun ended 18 times against random attacks (once without); the HUD itself was not looked at on screen.
- Dummy guards high or low as each attack needs (2026-11-05; two more choices on the row, "When attacked" and "After the
  first hit"): crouching, unless player 1's attack has to be guarded standing, read from the attack's record the way
  the game's guard test 0x0C048712 reads it (mvsc2.h). Seen headless from a fight state: a crouching heavy kick hit the
  dummy guarding standing and was guarded with the new choice (crouching); against a jump-in it stood up (that jump-in
  missed, so an overhead hitting a crouching guard was not seen). Over a random session (seed 21, 12,000 frames) it
  was hit 6 times while guarding against 9 for standing and 9 for crouching.
- Dummy gets up (2026-11-05): where it fell, rolling away, or at random. Nothing a player presses was seen to change a
  knock-down in this game (mvsc2.h), but the game's computer players may roll away as they get up (+0x236 below 0,
  chosen by 0x0C04DAAE): the row sets that for the dummy while it is down. Seen headless: a crouching heavy kick's
  knock-down, the dummy free where it fell 65 frames after the hit without the row, rolled about 500 back and free 71
  frames after with it; over a random session (seed 31, 14,000 frames) at random it rolled 4 times in 14 knock-downs
  (none in 18 with the row off).
- Nobody has played it by hand or listened to it yet.

- Online play with rollback (2026-11-11, port/netplay.h): 3000 frames rolled back 8 frames after every frame: every
  hash a plain run's. Two headless copies over localhost (30 ms lag, 15 ms jitter, 3% loss): 4,000 frames, 250 to 300
  rollbacks, the two sides' hashes the same; Mac host against a Linux x86_64 copy (the amd64 Docker image): 2,500
  frames, the same. Not played by people, on two machines or over the internet yet.
- Dummy's Action row, CPU (2026-11-11): the computer plays player 2's team (+0x525 set on its three slots, cleared
  again when another choice is made); CPU difficulty holds the computer's level word 0x0C2F847A at 0, 4, 9, 13, 18,
  22, 27 or 31 (mvsc2.h). Checked headless in a training fight, player 1 standing, 3,100 frames each: hit 10 times at
  difficulty 1, 22 at 8; none after the row went back to Off.

- 2026-11-12, training overlay as cps2recomp's (branch training-overlay): graphical frame meter, frame data with active
  and recovery, the input display without "5", Record and Replay exclusive, Guards All / After a hit / Standing /
  Crouching (All now stands unless the attack has to be guarded crouching). The hit's freeze is not known here, so a
  move's active frames include it.

- Unlock everything (Cheats page, 2026-11-12): the board unlocks 28 of the 56 characters (and every character's
  extra colours) as its level goes up (EXP from coins and time; the test menu's codes jump it to 24, 72 and 84). What
  is unlocked is a record in the backup memory (mvsc2.h), read into a live copy the select screen reads; the cheat sets
  every bit there and puts the backup memory's record back as it was after each frame (with its check, a CRC the code
  at 0x0C1F5D80 makes), so the player's own unlocks are kept. Checked headless: the select screen with no locked box,
  M. Bison (locked on a new board) chosen and fought, the backup record unchanged with valid checks after 6000 frames of
  EXP held high, and 3000 frames with the cheat off the same as main's. The colours' bits are set as the characters'
  are; choosing an extra colour was not tried.
- Widescreen's edges (2026-11-12): cut wherever the stage ends in any row (docs/VIDEO.md). `tools/check_wide_edges.sh`
  GAME=mvsc2 (all nine stages, both corners) passes; the loading screen before a session's fight is shown wide for
  10 frames with its corners black.

## Model viewer (2026-12-25)

Alternative modes, Model viewer (runtime/model.h; the facts in src/model.cpp, how they were found at its top). All 59
characters of the list on the nine stages or a plain colour. The animations are the character file's lists (pl_char_set's
numbers, A to Y, and Z with the last two), each a row of 20-byte frames. Only the point character is shown and controlled:
the whole team is made the one chosen as it is picked, and player 2's is held 110 over its head (no pushing, and the
camera stays on the character), left out of the picture by its colour sets. The stage is what is behind depth 0.004; the
shadow is the two strips of the shadows' own kind, player 1's first. The character's feet are followed two frames
behind (measured: the shadow against the record's screen place while walking).

- Strider Hiryu's X24 and X25 draw nothing of his (only other colour sets), so his check wants `EMPTY=2`.
- The stages hand a face colour on in polygon headers with no strips (the Factory's right end); video/model_view.cpp follows them.

## Facts found

- From the decompilation (2026-11-26; gibletto/mvc2-naomi-dc, tools/sym.py): the stages past 8 are the Dreamcast's
  other looks of the stages (sel_decide.c's stage_ex_tbl, compiled only for the Dreamcast; the arcade's files lack
  them), which is why 9, 12 and 13 left the board at the versus screen: the arcade has stages 0-8 only, so "alt stages
  9-16" is closed. Its arcade program has none of the Dreamcast training's switches (unlike CvS2's).
- Board page (2026-11-26): the test menu's GAME CONFIGURATION (decompiled test program): difficulty, damage, timer
  speed, game speed (players pick, normal, turbo), continue, join-in, event, each "As the board is set" or chosen,
  written into the system work (mvsc2.h). A training session's RAM had the US defaults the decompilation gives
  (difficulty 1, damage 1, timer 1, players pick, continue on) and damage 3 when chosen. The effects themselves not
  checked yet. The DIFFICULTY is the row of the computer's level tables (how fast its level rises through a game), not
  the level: hence "the board setting alone changed nothing" above.

- Names (2026-11-25): `tools/symbols.sh mvsc2` fetches the decompilation's routine names for our addresses;
  `tools/sym.py mvsc2 ADDRESS|PATTERN` (docs/READABLE.md, "Names from the decompilations").

- BIOS: copies itself to RAM 0x0C000000 and runs there. Before booting it checks:
  - The main board's revision, told apart by IPRD: the SH7091 has none, so the register reads 0. With IPRD answering,
    the BIOS takes the other board's 93C46 path at 0x5F7030 and stops with "ERROR 03 / BOARD MALFUNCTIONING".
  - The cart's X76F100 serial: six 8-byte sectors read with the password `iyhktmhm` from the set's default image, then
    a CRC over bytes 2-47. The check is at 0x0C021078.
  - The DIMM, comm and multi-board ports: unmapped registers must read 0xFFFF (else "ERROR 22"), and the G2 external
    bus floats (else "WAITING FOR MULTI BOARD SYNC").
  - The SH-4 RTC's R64CNT has to tick, the DRAM refresh counter RFCR has to count, and the sound driver has to answer at
    sound RAM 0x5C.
- The BIOS loads the program by PIO from cart offset 0xA0001000 to 0x0C021000 (0x250000 bytes, header at 0x360). The
  test-mode program is at cart 0x3C0000, loaded to 0x0C020000.
- Game file table at 0x0C229E64: (cart offset | 0x80000000 for M1-compressed, size rounded up to 32). The first
  compressed file is 0x88000000, 0x25EE0 bytes, DMA'd to 0x0DA00000 at boot.
- M1 compression: the mask is solved at load from that first stream. The dictionary bytes are all different, and the
  true stream decodes to 0x25ED0 bytes. The mask is never stored.
- Game delay loop at 0x0C1F9B88 (1,000,000 passes): called repeatedly during hardware setup. The translator or a
  rewrite can skip it.
- Another table at 0x0C2285D4: offsets 0x800000+ with sizes. Not yet identified.

- Render timing: render done must come a few ms after STARTRENDER (now 4 ms). MvC2 arms its wait for the end of a
  render after starting it (handler for ISTNRM bit 2 = its interrupt id 20 increments a counter at 0x0C3A6CAC; the
  wait at 0x0C2184C0 / timeout loop at 0x0C0271DE gives up after 167 ms). An end within ~1 ms was missed: one frame
  drawn in ten, inputs barely read.
- The game's Holly interrupt dispatcher maps ISTNRM bits to ids by the table at 0x0C269A0C (bit 2 → 20, bit 3 → 29
  (vblank in), 5 → 30, 6 → 19, 7 → 25, 8 → 24, 9 → 23, 10 → 22, 11 → 17, 19 → 18, 21 → 21); ISTERR bits by 0x0C269A64.
- Inputs: the game's decoded player 1 bits land at 0x0C2D6F25/27 (and 0x0C343DA0/BA); JVS start is 0x80 of player
  byte 0.

- Characters: six records of 0x5A4 bytes from 0x0C2D7088 (player 1 in slots 0, 2, 4; player 2 in 1, 3, 5): found by
  their opponent pointers (+0x20C) pointing at each other; health +0x420 (144 full), red health +0x424, character id +1,
  computer +0x525. Clock 0x0C2F8378 (shown copy 0x0C2F83BE). Gauges: fill 0x0C2F838E (16 bits per side, 0-143), level 0x0C2F8392 (byte per side, 0-5). The
  layout from the characters to the clock is the Dreamcast release's (marvelous2's notes) shifted by one constant.
- Credits: 0x0C3451F4. Music: streamed by G1 DMA from the cartridge straight into sound RAM (0x7D3F40.. buffers).

- The graphics library's calls (level 2, docs/VIDEO.md): NL's sprite put draws the fighters (the record's +16/+20 are
  the scale 5/3 and 15/7, art for 384 x 224 on 640 x 480); the HUD's text is NLSPRITE quads (4 x 7 words) from
  0x0C026C12; the model walker 0x0C025E08 / 0x0C025E4A draws a layer's models (5 the stage, 6 the gauges' frames,
  8 the round's banner, 11 the HUD), the layer in the first byte of its stack; the stage's big model comes from
  0x0C026682. NL's model entries 0x0C1F0E70 / 0x0C1F0E90 are model draws too.

- The round's record (0x0C2F8338, mvsc2.h; read from its routines): +0 the step (a table of routines at 0x0C23B6BC:
  0 set up, 1 and 2 the characters coming in, 3 READY, 4 the fight, 5 on), +0x03 set when the clock ran out, +0x12
  the step's countdown, +0x18 the two sides' three record pointers, +0x3E the result (0 player 1's side, 1 player 2's,
  0xFF a draw). A side is out when its three characters' health adds to 0; on time the side with more health left
  wins, but a round the computer's character 25 wins on time goes to the other side when byte +0x8B of the record
  0x0C2D6F84 points at is set.
- Guarding high or low (read from 0x0C047DB2 and 0x0C048712, mvsc2.h): an attack's record is the character's +0x174
  plus 28 times its +0x1A1; byte 2's low four bits say how it is guarded (0 either way, 2 standing, 4 crouching), bit 3
  that it cannot be. The guard test also asks the guarding character to be free in its guard move (+0x1D0 18 or 19).
- Guarding (not rewritten yet): with the dummy holding back, the guarding character's +0x005 and +0x006 are written
  by the hit reactions around 0x0C048924 (and 0x0C039C78's routine); the input record player 1's bits are decoded into
  starts at 0x0C2D6F24 (referred to from some 40 places).
- The stage (2026-11-05): one byte at 0x0C2D96A4 (the Dreamcast release's STG_ID, mountainmanjed/marvelous2, shifted
  by the same constant as the characters), written once as the versus screen begins by 0x0C030190: a fight against the
  computer (the game record's +0x84 | +0x85 at 3, a training session's too) takes a random row 0-3 and column 0-5 of
  the table at 0x0C23B168 (rows of 8 stage numbers); the other modes a row from a character's +0x510 and the column at
  the record's +0x81. 0 Airship, 1 Desert, 2 Factory, 3 Carnival, 4 Swamp, 5 Cave, 6 Clock tower, 7 Ice river, 8
  Abyss (which also sets the record's +0xAB). The Dreamcast's 9-16 (other versions of the stages) are not on this
  board: 9, 12 and 13 left it at the versus screen or barely running.

## Not checked by a person

Nobody has played it, watched it in a visible window or listened to it. The pictures are from the headless runner and
from the game program with a hidden window.
- Player 2 joins (training): taps player 2's Start while the computer holds that side (+0x525); Tab or the menu's Control
  player 2 lets one player choose the other team. Checked: joined, team chosen, dummy crouching.
- Training mode (2026-11-05): the in-game menu's first row, Training mode, then Start: the board is reset and driven
  unseen (credits kept, player 1's Start until 0x0C2D6FA0 has bit 0, then player 2's until bit 1) to the character
  select (scene 2, both in: about 1,200 frames after the reset, a few seconds at full speed). Player 1 chooses its
  team (three characters, their assist types, the speed); once its first record's +0x1E is 3 and +0x06 is 3 (speed
  chosen), player 1's controls work player 2 until player 2's +0x1E is 3 (the speed is player 1's alone). In the
  session health and the clock are always held; the other training rows work as switched. The round is kept on the
  frame the round step 0x0C2F8338 becomes 4 ("FIGHT", 200 frames after 3 "READY") for Start over (Backspace, a
  gamepad's left shoulder, or the menu): the middle as the round began, or sides swapped (the two on-stage records' x,
  +0x34), and since 2026-11-05 either corner: the players 1245 and 1145 out (a player pushed into the corner stands at
  1245) and the camera put there with them (its eight copies at the most it goes, 960, and the picture's edges;
  mvsc2.h has the camera's routine 0x0C024F0E, which then keeps it there). Seen headless with --start-over in a random
  training session: the right corner, and the left corner swapped, still there 100 frames on (the camera at 960 /
  -960; the pictures show the stage's ends). Stage (2026-11-05): the session keeps 0x0C2D96A4 at the stage chosen
  until the round is fought (the game's own choice by default); each of the nine was seen in a headless training
  session's fight (the session driven with random play). Checked with the game program, hidden window: menu, the way
  there, both teams chosen with player 1's controls, the fight with the dummy crouching and the readouts, Start over
  (middle; swapped).
- Training brought level with cps2recomp's (2026-12-20, runtime/dummy.h, docs/TRAINING.md). Checked headless from three fights: each
  Guards choice; advancing guard (act 18, +0x1DD at -1) and variable counter (act 28; none while an assist of that side is
  still out, the game's rule); throw techs (act 27, no damage); rolling away; record, replay, the answers; health back 90
  frames after the last hit; clock. Dizzy (act 12) was set in RAM, not reached by hits: 120 frames on its own, 25 mashing. With the
  features off, 7,000 frames of random play hash the same as before.
