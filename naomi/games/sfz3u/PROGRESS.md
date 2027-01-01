# Street Fighter Zero 3 Upper (NAOMI, GD-ROM, set sfz3ugd: Japan, GDL-0002): progress

Capcom's 2001 arcade update of Street Fighter Zero 3 (Alpha 3), with the characters the Dreamcast version added. It
plays, with free play, save states, match replays, online sets and a training mode as Capcom vs. SNK 2's. Everything
below was seen headless; nobody has played it by hand.

## State (2026-12-07)

- Boots in C++ (no BIOS) through LOADING GAME NOW, the Japan-only warning, the Capcom logo, the attract and the title;
  free play; the player select (character, ism, Normal/Turbo speed), the story text, the VS screen and a match
  (Ryu vs Sakura with random play: hits, supers, counter hits, the HUD and its gauges all as they should be).
- The board's DIMM, the GD-ROM and its PIC (317-5072-com) as Capcom vs. SNK 2's: nothing new in the machine. The C++
  boot picks Japan from the disc's header.
- Picture: level 1 at the board (`video_source = board`; no routine hooks yet). 640 x 480, 4:3; no widescreen.
- Sound: the driver it uploads is translated (docs/SOUND.md section 8, `tools/check_sound.sh`), since 2026-12-27.
  Not listened to.
- Translated: the block list is from a recorded match plus tools/explore.sh (2 seeds: arcade, versus, the attract,
  the test menu), 25,741 blocks; the attract to frame 12,000 runs with none interpreted, and `tools/check.sh` gives
  7,000 frames of the recipe the same as the interpreter, none interpreted. 38 blocks (8C00F400/FA00/FA26 among them,
  as in Senko no Ronde) are not in the set's RAM at load and stay with the interpreter.
- Side art: the title (game.cfg side_art_1, frame 3600, before its credit line comes up).
- Features: free play (credits at 0x0C4730C4, a byte, kept at 9 when under 2; found from dumps at 0, 1 and 2 coins,
  and poking 7 showed CREDIT(S) 7 on the title).
- The fight in RAM (src/sfz3u.h, each field with how it was found): Alpha 3's player record on the SH-4, 0x45C a
  player from 0x0C4202E8, little-endian, most fields 0x40 on from Alpha 3's; the steps (halved), the clock, the
  camera, the choices, the thrown things (24 records of 0x158), the stage, the rounds won and the match's losers.
- Training mode (PR #81), each checked headless from a session's fight (Ryu against Ken, both Z-ism):
  - the session: both characters chosen with player 1's controls, then the fight with health and the clock held; the
    Stage row (38 stages: every stage number 0 to 0x47 held into a fight, a still of each; 0x2B-0x36 and 0x43 on hang on
    the loading screen, so they are not offered), checked from a reset with two of them; Start over in a corner,
    sides swapped (stills);
  - hit boxes (head, body, legs, push, attacks, and the thrown things' attacks: a standing HP's attack box out for its
    two active frames, beside the arm's hurt box). Where they are (2026-12-21): the game's picture is Alpha 3's 384 x 224, each
    line twice, 8 lines down the board's 480 (they were drawn as if it filled them, from the one height measured then), and height
    0 is on Alpha 3's line, 239: a CPS-2 Alpha 3 picture (cps2recomp's) of Ryu and Ken standing, laid over this game's with
    both games' places and cameras, matches to the pixel there and nowhere else 6 lines or 4 dots round. The picture is three
    frames behind the RAM (a place written by hand showed three frames on): runtime/shown_boxes.h. Seen standing,
    crouching, walking, jumping with the camera up, on both sides, with a fireball out and hits; input display; combo readout (a standing HP: 16); frame data (a
    standing HP from afar: startup 6, active 2, recovery 24; close: 4, 4, 20; a crouching LK: 3, 4, 5, +3 on guard);
    the frame meter; stun and guard (a guarded HP took 15 of the guard gauge's 60, and drained back after);
  - gauge refills (0x15E, 0x90 in every ism; the round starts it full in versus play anyway) and Infinite guard gauge
    (+0x21D held at 0: 60/60 through a run of guarded hits that took it to 9 without);
  - the dummy: stand, crouch, jump (stills), CPU (the record's +0x165 set, the computer fights); CPU difficulty
    (+0x167, the computer's level 0-31: the arcade's first opponent had 7; held at 0 the computer hit an idle player 1
    13 times in 2,000 frames, at 31 30 times, the game's own, 16 in versus play, 35); Guards All, After a hit,
    Standing, Crouching, At random (a run of hits and guards mixed); Gets up with a quick rise (two kicks while it
    falls: knocked down by a Shoryuken, it rolled as it landed and could act at 81 frames from the hit instead of 101;
    after a sweep the game took none); record, replay and reversal are the toolkit's, as Capcom vs. SNK 2's (not
    checked here).
- Training brought level with cps2recomp's through runtime/dummy.h (2026-12-20, docs/TRAINING.md), each from a session's fight:
  - Air recovery, two punches: after a light punch hit a jumping dummy (Ryu against Dhalsim, both Z-ism) the dummy landed at 623
    with the row off, and flew three other ways with Neutral, Forward and Back. After a crouching HP or a Shoryuken the game
    takes none, and an X-ism dummy has neither this nor the quick rise;
  - Alpha counter while guarding (Ken, Z-ism, guarding Dhalsim's MP); throw techs (17 and 19 off without, 8 and 10 with); Guards always, first
    hit only, standing only; the answer with the recording; the computer at level 8;
  - how a hit has a player reel is at +0x64 (3 hit up into the air, 4 knocked down), its step at +0x07. The V-ism's timer, the
    counter hit's flag and the throws' ranges are not located.
- Online sets (Game::matchResult): the match's losers (0x0C42018A) set on the frame of the knock-out that ends a match:
  NAOMICOMP_SET_LOG over two-round matches with health capped: result 1 at player 1's second knock-out (frame 3924),
  2 at player 2's (3875), 0 before; versus while both players are in and the computer plays neither. A draw (3) is not
  seen.
- Checks: with the training mode off (`--features free_play=1`, a two-player match of random play) main RAM at frame
  7,000 is the same, byte for byte, as main's build. `--rollback-test 4` with NAOMICOMP_ROLLBACK_CHECK=1 in a session's
  fight of random play: the same with the readouts, the gauges, the dummy's guards and quick rise on (the Guards row's
  state is kept by frame number, so frames run again start from the frame before's). Record, replay and reversal keep
  their state outside the board, as in every game here (online play turns the training mode off).

## The model viewer (src/model.cpp)

- Animations: the record's +0x190 points at four lists of first frames (found from the routines around the one that steps
  +0x1C, named by NAOMICOMP_WATCH); 186 to 499 a character. A frame is ten bytes: its time, a byte whose bit 6 ends the move, the signed
  step to the next at +6.
- The character: +0x142 held from its choice to the match, for both players; the stage by the bytes the training session holds.
- The second player: +0x233 has the camera not follow it (tested for each player before the camera's sides are worked out), held
  frozen high above the first: to one side the game brought it back to the picture's edge, with its shadow.
- The picture: player 1's pieces are palettes 0 to 4; the panel's plain textures are at 0xBDD800 to 0xC3D800, everything
  else plain in front of depth 0.01 is the stage's (the ship's man and lamp: compared with the game's own picture).
- `tools/check_model_viewer.sh sfz3u`: all 28 characters. Juli and Juni have one animation each with nothing drawn.

## Finding things

- Start = 0x8000, light punch = 0x0200 (`--press FRAME:COUNT:BITS`). The recipe in tools/explore.sh: free play,
  Start at 2210 (title), light punch at 2500 (character), 2800 (ism), 3100 (speed), then every 150 frames from 3500
  to 4400 through the story text; the match from about 4600.
- `--save-state`/`--load-state` take absolute frame numbers: a run from a state saved at 2200 needs `--frames` past
  2200.

- `--poke FRAME:ADDRESS:BYTE` reads the byte in hexadecimal (16 is 0x16).

## Next

1. The dummy: the Alpha counter (a guard action), throw techs, air recovery where the game has it (which hits allow it).
2. Board settings in the menu; widescreen; the sound driver in C++; the hidden characters (as CvS2's Unlock everything).
