# Ikaruga (NAOMI, GD-ROM, set ikaruga: Japan, GDL-0010): progress

Treasure's 2001 shooter, the first naomicomp game made for a monitor on its side. Everything below was seen headless;
nobody has played it by hand.

## State (2026-12-05, issue #59 round)

- Boots in C++ (no BIOS) through the board's own brightness screen (Start leaves it; it counts down otherwise), the
  Treasure logo, the attract demo and the title; coins or free play; the mode select (trial: stages 1-2, normal: all
  five) and stage 1 with random play.
- The board's DIMM, the GD-ROM and its PIC key as Capcom vs. SNK 2's: nothing new in the machine.
- Picture: level 1 at the board (`video_source = board`; the library is not Kamui2, no routine hooks). The board draws
  640 x 480 with the game's top at its right: `rotate = 270` turns it upright (port/turn.h) in the GPU presenter, the
  shader path, screenshots and the headless `--shot` (NAOMICOMP_SHOT_RAW=1 for the board's own), in a 3:4 window.
- Sound: the driver it uploads is translated (docs/SOUND.md section 8, `tools/check_sound.sh`), since 2026-12-27.
  Not listened to.
- Features: free play (credits at 0x0C13BDE8, 32 bits, kept at 9 when under 2), and a Training mode page (in the menu's
  Training tab; there is no training session as in the fighting games, these work in an ordinary game):
  - Infinite ships: each player in the game kept at two in stock.
  - Release gauge full: all twelve boxes.
  - Can't be hit: the player record's own "skip the hit" bit, held.
  - Start at chapter 1 to 5: the mode select's next scene (chapter 1's 6) swapped for the chapter's at the scene
    dispatcher (a native call at 0x8C0791A8). All five seen starting, with their own files loaded.
  - Input display: S shot, P polarity, R release, the stick as a keypad number; drawn upright over the turned picture.
  Checked (again with everything of issue #59 on, the Board page's extend types and hard reaching 23 more blocks,
  recorded into the list: 0 interpreted after): `tools/check.sh` 4,000 frames in chapter 3 with every feature on, translated against the interpreter, the
  same, nothing interpreted (chapters 2 to 5 recorded into the block list); `--rollback-test 4` over 2,600 frames with
  every feature on, the same hashes as a plain run. Seen in a window: the input display upright, the gauge full.
- More training (issue #59), on the same page: **Hit boxes** (What hits the ship, or Everything) from the game's own
  five hit lists (0x0C1E7EA8: cores, absorbing fields, shots, enemies, bullets), circles as its test has them
  (0x8C055338), drawn where the play is shown (x 240 + 8.33x, y 320 - 8.33y on the picture standing, fitted at the
  ship's limits and checked over every body in shots of chapter 1) two frames late, as the board shows them
  (runtime/shown_boxes.h; one frame late, as at first, they were a step ahead: the stick moved the ship's circle a frame
  before the ship; now both on the same frame, and the bullets' circles in the bullets' middles). A ship that can't be hit puts no core in the list:
  its core is drawn from its record. **Chain readout** (the chain, most in a row, the chapter's in all, the energy
  absorbed) and **Keep the chain** (a native call at the routine each kill counts in, 0x8C082CA0: a kill of the other
  colour in the middle of three finds none begun, so the chain goes on; with random polarity the chain broke 5 times
  in 3,000 frames without it, never with it).
- **Practice point** (the Game page, every naomicomp game): set (\\, a gamepad's right stick click), back (Backspace,
  the left shoulder), Replay the last attempt (]); `--point-set/--point-back/--point-replay FRAME` for checks. A replay
  from the point gave the attempt's picture again, pixel for pixel but the REPLAY notice.
- **Straight to the title** (on in the enhanced preset): Start pressed on the brightness screen by the board's frame.
- **The Board page** (the launcher's card): Difficulty (user select, easy, normal, hard), Extend (none, types 1-3),
  Player stock (1-9), held in the game's copy of GAME ASSIGNMENTS (0x0C1E4054; found in the test program's RAM by
  stepping each, then the same bytes in the game's). Seen: the title says HARD and 5, and a game began with 4 in stock.
- **Screen** (set before the game starts): stood up, or as the board sends it either way round, for a screen on its
  side; the readouts and hit boxes turn with the picture (port/hud.h SetHudTurn, SetBoxTurn). On a CRT (Arcade monitor) as the board
  sends it unless the other way round is chosen. **Scanline direction** (now the toolkit's, for every game with `rotate`): Auto (the default: across on a
  window wider than tall, the cabinet's way on a taller one), down the screen as on the cabinet (the board's picture
  shaded, then turned), or across the stood-up picture.
- **Side art**: the title, from the power on with Start pressed on the brightness screen (game.cfg's side_art_press,
  new), stood up (the run turns the picture; the pixel's shape 3:4).
- **Input lag**: 5 frames from a press (the stick, moving the ship) to the picture, five tries agreeing (the readout now
  looks at any game that says when it is played: Game::playing). Run-ahead Auto stays at none on the mini: Ikaruga run
  three times a frame came to 32 fps.
  With run-ahead the readout's line is wider than the picture standing: a line too wide is drawn in the small font,
  its dots smaller until it fits (port/hud.cpp; it was left out before).
- **Online**: two players over a fake link (30 ms, jitter, loss) for 4,000 frames, about 180 rollbacks each side, the
  same hashes both sides. Rewind seen going back in play.
- Readouts over a turned game are laid out on the picture as shown (480 x 640, upright), in the GPU presenter, the
  shader path, screenshots and the headless `--shot` (NAOMICOMP_DRAW_BOXES too): a game's HudLine and HudBox positions
  are fractions of the upright picture. HudBox can be round.
- How things were found (src/ikaruga.h has the addresses): the stock from dumps over deaths and screenshots of the
  stock; the code that takes a ship off by a watch on the stock (0x8C087E50, in the player record's state machine);
  the hit by a watch on the record's state byte (2 playing to 3 hit at 0x8C087D82) and reading the test before it;
  the gauge from dumps over a run that held fire without switching (0, 34, 72, 87, 107, 120); the chapter by reaching
  chapter 2 with Can't be hit on, diffing, and breaks on the scene table's cases; the chain by logging the players'
  table through play; the hit lists from the code that clears them each frame (0x8C08A6E8) and the pass that tests
  them in pairs (0x8C08AB66).
- Gotchas: `--no-draw` changes this game's timing (dumps at frames 600 apart came out in identical pairs); find things
  with the picture drawn. Shots need it too (they are black without). A feature's state kept outside the board's memory
  goes wrong under rollback: count by the board's frame (Straight to the title did, and the rollback test caught it).

- **Slow motion and frame advance** (2026-12-06, the rest of issue #59): the Training mode page has the Speed row at
  its top (as spelunkomp's) and Frame advance (stops the game, its frame's number at the bottom; O or a gamepad's
  right trigger a frame on; P or the row again plays on), in port/main.cpp for every game with that page. Seen: the
  rows on the Training tab in the 3:4 window (`--menu`), the row stopping and starting the game (`--frames` checks
  never stop, so the stopped picture and its number were not seen in a window).

## Next (what issue #59 still has)

1. Straight to a chapter's boss. The chapters are scripts (chapter 1's at 0x8C0E0F80: opcodes with times in
   microseconds, 0xd a time and a routine), with no plain chapter clock in RAM: the interpreter is to be found.
2. Score saving: the board's backed-up memory (sram.bin) is kept and the game writes its bookkeeping there; whether
   its ranking is kept was not seen (a game with a high score is still to be played to its name entry).
3. Attract mode (every naomicomp game: the board started again on its own show), a custom soundtrack (none in
   naomicomp yet).
4. The sound driver in C++ (the ARM runs the game's own), and someone listening to it; slowdown against a board.
5. The menu turned with the picture when Screen is as the board sends it (only the readouts turn now).
