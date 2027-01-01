# Melty Blood Actress Again Version A (NAOMI, M4 cartridge, set mbaa: Japan, Rev A): progress

The first game on the M4 board. Everything below was seen headless; nobody has played it by hand.

## State (2026-12-04)

- Boots in C++ (no BIOS): Ecole's warning, the CRIWARE and Type-Moon/Ecole logos, the title, the opening movie; coins and
  Start or free play; the character, style and colour; the story scene, the stage map, VERSUS, fights against the
  computer and between two players.
- What the board needed that no other game here does:
  - **The M4 cartridge** (machine/m4_cart.h, from MAME's naomim4.cpp): a stream cipher over the header and the program,
    its key read from the player's PIC dump at load, never stored. The game's data files are not ciphered.
  - **The SH-4's MMU for the store queues** (machine/sh4.cpp Translate): the game's thread kernel maps them in the UTLB and
    turns the MMU on. Without it the threads' saved work went astray (garbled textures, then reads through garbage).
    Only the store queues are translated. The game also maps a page at 0x0C010000, which is where it already is.
  - **The TA's YUV converter** (machine/yuv.h), for the movies. 4:2:0 input only; 4:2:2 is reported, not done.
  - **An end of list with no list open** ends the list it names and raises its interrupt (machine/pvr.cpp,
    video/native_board.cpp): the game's library waits for the interrupts of lists it left empty.
  - **The I/O board's command 0x33** (machine/mie_native.cpp): the poll, then the periodic request sent for the next. Checked
    against the firmware's own replies (`NAOMICOMP_MIE_SHADOW=1`): 2,000 compared, two differ (an empty request, and the first
    poll before any reply). Without it neither coins nor controls arrived.
- CPU: translated (the block list: attract, a fight, a two-player fight, tools/explore.sh with three seeds). tools/check.sh
  over 5,200 frames (coins, the select screen, a fight with random play): the same, none interpreted.
- Picture: level 1 at the board. Against the model (`NAOMICOMP_VIDEO_SHADOW=1`) over 5,400 frames into a fight: 4,692 renders,
  134,573 interrupt states and 159,322 register reads compared, none differ.
- Sound: the driver it uploads is translated (docs/SOUND.md section 8, `tools/check_sound.sh`), since 2026-12-27.
  Measured only (stereo, 21 samples clipped in 91 seconds); not listened to.
- Rollback: `--rollback-test 4` over 299 frames of a two-player fight with random play: the same hashes. A state is 72 MB; a
  frame run again took 8.6 ms on a busy Mac. A save state from the select screen goes on the same. A match between two
  copies not run.
- Online sets (2026-12-06): the rounds won (src/mbaa.h kRoundsWon), read once the fighters are let go at the match's
  end. Seed 5 of a two-player random run: player 2 won 2-0 (result at 11,406), then player 1 won the challenger's match
  2-1 (28,637); shots of both show the round marks.
- Input lag: a press is taken by the game after 3 frames and shows in the picture after 5, the same with the board's
  PowerVR model: nothing added.
- Features: free play; a training session (both players in, player 1's controls choosing for both, the select clock held,
  Start over in all six places: all seen); health refill once a combo is over, infinite time, the magic circuit kept, input
  display, combo readout, frame data and meter, hit boxes; the dummy's actions, guards, reversal, record and replay.
  Seen: All guards a standing A, a crouching B and a standing C crouching, and a jumping B standing, as plain guards.
  After a hit: the first hit lands, what follows is guarded. The reversals (a jump, A, B, C, the shield) come out on the first
  free frame, after a hit and after a guard: the game takes a press three frames late, so the dummy presses through the stun.
  Record and Replay, and the circuit kept at 100, 200 and 300%, seen too. Standing guards may be EX Guards.
- Frame data seen (Crescent Moon Sion): standing A 5 startup, 4 active, 7 recovery, +2 on guard; crouching B 7, 6, 13, -3.
  Not compared with published tables.

## The model viewer (src/model.cpp)

The characters listed are each of the 28 that can play a round, once in each of the three styles (each has its own
actions; Dust of Osiris once). Written into player 1's select entry while choosing; player 2 is Sion Tatari (Sion when
player 1 is Sion Tatari), and is marked not in use in the round, as is a second body, so the camera follows player 1
alone. An animation is an action of the character's data (up to 1000 places, listed as A to D by 250), a frame its place
in it, held by the hit's freeze. Actions that can never be seen (every frame transparent or off the screen) are left out.
An action's effects are part of the picture (the added-light ones do not show against white). Some listed actions draw no character
(a speck, nothing at all, or only a faded shadow), so the viewer's check needs EMPTY=2 for Mech-Hisui (C87, C88) and
Neco-Arc (C240, C242), and EMPTY=3 for Satsuki (C240 to C242); the others pass as they are. Not solved: black
silhouettes (Miyako has some) lose their lowest black pieces on a plain background, being taken for shadow. The style numbers 0, 1 and 2 are Crescent, Full and Half, as the select screen shows them. One stage: the versus game always gives the same one and no way to choose
another was found (the word at 8C371024 names the stage's fade file, stays 0 and changes nothing when poked). Not listed:
numbers 19, 29, 32 and 33, which have names but no round with them ever began. Summoned objects apart from an action's
own effects are not shown.

## Facts (src/mbaa.h has the addresses)

- The fighters' records were found from health (11,400 at a round's start, falling with each hit); the rest from a range of
  RAM logged every frame (`--log-ram`) over scripted moves: a hit, a guarded one, a whiff, a jump, a special, a shield, a throw.
- The camera and the ground: x from dumps with the fighters placed by hand, fitted to the pictures. The picture shown is of the
  RAM two frames before (a fighter moved by hand showed two frames later), so the boxes are drawn two frames late (runtime/shown_boxes.h since 2026-12-21: by the frame buffer shown).
- A dummy that presses back only as an attack lands gets an EX Guard, so the guards hold it all along.

## Next

1. Widescreen: the stage is drawn in 256-pixel tiles, only those that touch the board's 640 columns, so past its edges the
   picture ends in uneven places. The game's own test has to take the wide picture's width, as Guilty Gear XX's (wide.cpp).
   `video_wide_scene = 0x0C217980:1` is a fight. The HUD's depths are not known.
2. The computer as the dummy: what marks a side as the computer's is the byte at +6 of its record (src/mbaa.h kByComputer:
   made 0 in a fight, the side answers to player 2). The other way, a person's side given to the computer, is not tried.
3. The dummy's recovery in the air and getting up; a Stage row.
4. The other characters looked at, above all those who fight in pairs; the board's test menu's game settings.
5. The sound driver in C++; the other version, Act Cadenza (`meltyb`).

The model viewer's check: up to three animations a character draw only a shadow (`EMPTY=3`, Satsuki; characters 42 to 44 and 54 to 56 two). It was run with
each frame held for 4 frames of the game at most, to finish in time.
