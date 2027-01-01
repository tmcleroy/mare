# Dolphin Blue (Atomiswave, set dolphin): progress

Sammy's 2003 shooter, the second game on the Atomiswave board.

## State (2026-11-22)

- Sound: the driver it uploads is translated (docs/SOUND.md section 8, `tools/check_sound.sh`), since 2026-12-27.
- The set: MAME's `dolphin`, every file's SHA-1 as MAME's `dc_atomiswave.cpp` lists it.
- Boots in C++ (the Atomiswave boot HnK added: no BIOS code runs) with nothing changed in the toolkit: the Atomiswave
  logo, the opening, the title, stage 1.
- CPU: translated (games/dolphin/block_list: 29,022 blocks; see "Translation" below). The gate (tools/check.sh) over
  the recipe's 3,400 frames: the same, none interpreted. A held-out random game (seed 77, 30,000 frames, stage 1 and
  its continues): 43 of 14 billion blocks interpreted (594 before the explore rounds); another (seed 99, 60,000 frames,
  player 1's lives held, through the stages): 4 of 25 billion.
- Features: free play (a coin through the board's coin switch whenever the credits fall under three, as HnK's; the
  first coin takes the attract loop to the title, so the opening is skipped). Save states: the toolkit's;
  `--state-test 1100:1300` the same after loading.
- Widescreen (2026-11-22): 16:9 while a stage is played (the game's mode byte at 2), the HUD at the edges or as on the
  board; the title and the continue screen 4:3. The stages are 3D and already drawn past the board's edges; the
  render's pieces stand for calls (as HnK's) and the HUD is told by its depth (game.cfg). Seen headless (software
  renderer, 854 x 480): stage 1, the sea stages after it, the underwater stage (the HUD as on the board: stage 1
  only). `--edge-report` over 338 wide frames of stage 1: at most 23 pixels uncovered a frame (outlines). One stretch
  of stage 1 had a bar at the left edge (the toolkit's cut where the stage is not drawn). `--frame-hash` over the
  recipe the same with it off and on. Shots 200 frames apart through two stage changes found no screen between stages
  (they run on into each other). Not seen: in a window, the GPU renderer, a boss's end, the ending.
- Input lag (2026-11-22, headless): Shot pressed on frame 10,010 of stage 1 (from a saved state): one byte (the input)
  differs that frame, the game acts on the next (937 bytes), the picture shows it on 10,013; the same with widescreen
  on and with the board's PowerVR model (NAOMICOMP_VIDEO_MODEL=1). Nothing added. The window's presentation not
  measured.
- Speed: 167 fps headless with no picture drawn, 30 with the software renderer drawing (the Air busy with other work);
  the window paces at the board's 59.94 Hz, and the Atomiswave fast boot ends where the board starts (HnK's fix, the
  toolkit's).
- Online play: `--rollback-test 4 --frame-hash` over 599 frames of both players random in stage 1: the same hashes as
  a plain run. A match between two copies not run.
- Cheats (2026-11-23): Infinite lives (off unless chosen): each player in the game (lives 1 or 2) is kept at 3; a
  player not in (0) is left alone. Seen headless: both players walking into the enemies from frame 2,500 of stage 1
  still had 3 lives each at 4,700 (without it player 1 was out by 4,100, player 2 down to 1); with player 2 not in,
  its lives stayed 0.
- Buttons (2026-11-23): A Shot, B Jump, C Special (a spinning ring attack); D did nothing pressed alone. Each pressed
  alone in stage 1 and shot.
- Seen headless only (the software renderer): the logo, the opening, the title with free play, the stages played
  randomly (with player 1's lives held, through the sea stages to the underwater one). Not seen in a window, not
  listened to, nobody has played it.

- Widescreen in play (issue #52, 2026-12-06): stills every second frame of stage 1 (frames 1500-3500, random play)
  and every 40th to frame 20,000 (through the stage's boss, the tank, and its end), software renderer at 854 x 480,
  and a 10-second video of the game program (GPU, hidden window, 1708 x 960). Two things were wrong: the black bands
  drawn at the top and bottom as a stage begins and ends (list 2, 1/w 10, the board's whole width) stopped at the 4:3
  picture's sides, and player 2's PUSH START BUTTON (at 1, the sea's depth) stayed where it is on the board while
  player 1's HUD went to the left edge. Both fixed (game.cfg `video_wide_bands`, `video_wide_hud_inside`; VIDEO.md).
  Left as the game draws it: the sky's 3D plane does not reach the left edge in some of stage 1 (a dark wedge), and
  the sea's polygons along the bottom edge; nothing popped in at the sides frame to frame, the HUD and the boss in place.

## Translation

tools/explore.sh has a recipe for dolphin: free play, and player 1's lives held at 3 (0x8C2486C8) so random play goes
on through the stages instead of ending at the continue screen in stage 1; no picture drawn (167 fps; the same blocks
run as drawing). Rounds: seeds 1-3 at 30,000 frames with the attract loop and the test menu (10,478 new blocks, 6,872
of them the attract loop's), seeds 4-6 (153 new), then with the lives held seeds 7-9 at 60,000 frames (5,091 new, the
later stages), seeds 10-12 (165 new: 21 to 2,141 of 25 billion blocks interpreted in each run).

## Facts found

- The game's mode, 0x8C248698 (written as 32 bits): 0 the title, the attract loop and the continue screen; 1 before
  the first stage (the "強襲!" picture; also seen in the attract loop); 2 from the first stage on, through every stage
  (written six times in 40,000 frames). Found from RAM dumps on the title, the introduction and stage 1.
- Player 1's lives, 0x8C2486C8 (32 bits; player 2's four bytes on, 0x8C2486CC, 0 until player 2 joins with Start,
  then 3, one off each death): 3 at the start, one off each death (the HUD's "x2" shows those left besides the one
  played); at 0 the continue screen. One hit kills: the bar at the bottom is the shot's power (MAX), not health.
  0x8C2486DC goes between 2 and 0 during play and is not the lives (held at 2, the game still ended).
- The stage's clock, 0x8C248690 (16 bits): the seconds at the top, 59 down, set back to 59 as the stage goes on.
- The credits shown: 0x8C3AD754 (a byte; a copy at 0x8C3AD756), 0, 1, 2 with each coin. The byte 12 before it, the
  free-play byte of Sammy's coin library in HnK, is not this game's: held at 1, the title still asked for coins.

## Not there yet

- Whether D (or C with another button) does anything; a boss's end and the ending seen; a window and the GPU renderer.
