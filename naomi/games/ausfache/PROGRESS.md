# Akatsuki Blitzkampf Ausf. Achse (NAOMI, set ausfache): progress

Subtle Style's 2008 fighter for the NAOMI, made from its own PC game.

## State (2026-12-26)

- The set: MAME's `ausfache`, a cartridge of the M4 board. Nothing in the toolkit needed changing.
- Boots in C++ with no BIOS code run: the logos, the title, the attract show, the character select, the fights, the
  winner's screen, the next opponent, the continue screen.
- Sound: the driver it uploads is translated (docs/SOUND.md section 8, `tools/check_sound.sh`), since 2026-12-27.
- Seen headless only (the software renderer); nobody has played it, listened to it, or seen it in a window or with the
  GPU renderer.
- CPU: translated (block_list: 23,740 blocks, from the attract show, the test menu, random games, both players and training
  sessions with every fighter; on two fresh seeds of 20,000 frames 428 of 9.8 billion blocks went to the interpreter).
- Checks: tools/check.sh over 6,500 frames of a random game and 6,500 of a training session: interpreter and translated code the
  same. tools/check_rewrites.sh, tools/check_dummy.py, a save state (3,650 to 3,800) and --rollback-test 6 passed.

## Facts found

All in src/ausfache.h. How:

- **The credits** are the coin library's own (0x8C0FBDE0). The word on the title's line (0x8C19E3F4) is written again from
  it each frame: put 9 there and the screen says 9, but Start takes no credit.
- **The fighters**: the two sides' blocks from dumps of a match, the fields each seen to do what it is named for (walks,
  attacks, guards, throws, a stock spent).
- **What is thrown** is not on the fighters' lists: it has records of its own, found from where the hit test reads boxes.
  The game's box for a ball is its front half; that is what is drawn.
- **The board's settings**: stepping each in the test menu. ROUND TIME is read as the title comes up, not in a match.
- **The pieces' visibility** is tested in two places against the board's own 640 columns; the results are used by the
  drawing only. Those tests are widened while a match is shown wide.

## How each feature was seen (headless)

| Feature | How it was seen |
| --- | --- |
| Free play | the credits kept, a Start takes one |
| Training session | from power-on to the fight, player 1 choosing for both sides |
| Stage | all thirteen |
| Readouts | the combo's figures against the health; Akatsuki's A: startup 4, active 3, recovery 9 |
| Hit boxes | on the bodies, attacks and a ball, in pictures |
| Widescreen | all thirteen stages, both of a stage's ends, the introduction, a K.O., the second round |
| Dummy | recorded and replayed to the frame, jumps, crouches (tools/check_dummy.py) |
| Board page | each setting in the game's own memory |
| Online play | two copies over a fake link (50 ms, jitter, loss): 1,496 frames the same on both sides; a whole first-to-3 set, 3-2 over 54,701 frames and 3,965 rollbacks, the same |

## Not there yet

- Three stages (the plain, the ruin, the container ship) keep some 30 black columns at the wide picture's right: the game's own
  backdrop is black there.
- With widescreen on, the game's drawing lists and the BIOS library's timers differ from a run without it; the fighters and the
  match do not. (Online, both players' widescreen is made the same.)
- Frame data does not take out the freeze as a hit lands, so a move that hits can read a few frames long.
