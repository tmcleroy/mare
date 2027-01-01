# Guilty Gear Isuka (Atomiswave, set ggisuka): progress

Arc System Works' fighter for up to four on Sammy's Atomiswave, on Guilty Gear XX's engine built again.

## State (2026-12-26)

- The set: MAME's `ggisuka`. Two of its ROMs overlap (game.cfg says how).
- Boots in C++ with no BIOS code run: the logos, the opening, the title, the attract show, the character select, fights
  against the computer and between two players, the winner's screen, the next opponent.
- Sound: the driver it uploads is translated (docs/SOUND.md section 8, `tools/check_sound.sh`), since 2026-12-27.
- Seen headless only (the software renderer); nobody has played it, listened to it, or seen it in a window or with the
  GPU renderer.
- CPU: translated (block_list: 30,964 blocks, from the attract show, the test menu, random games, both players and training
  sessions with every character; on two fresh seeds of 20,000 frames 71,859 of 14.3 billion blocks went to the interpreter).
- Checks: tools/check.sh over 6,500 frames of a random game and 6,500 of a training session: interpreter and translated code the
  same. tools/check_rewrites.sh, tools/check_dummy.py, a save state (1,900 to 2,300) and --rollback-test 6 passed.

## Facts found

All in src/ggisuka.h. The globals were found by the code that loads them, matched with Guilty Gear XX's by its instruction
words, then seen in a running game. How the others were:

- **Credits**: a record for each of the four sides, with its credits, its coins and whether it may start. Start does nothing
  while the last is 0, whatever the credits.
- **Facing** changes only with the Turn button, never worked out from the positions.
- **The stage** goes by a table from the last side's character. The number is taken and the stage loaded in one frame, so the
  Stage row changes the routine's argument, not memory.
- **The board's settings**: the test menu's table says which bits each is in; the game takes them apart into places of its
  own as it starts, and those are what the Board page holds.
- **Characters**: 1 to 20 are the ones on the select screen; 21 is Leopaldon, the last opponent.

## How each feature was seen (headless)

| Feature | How it was seen |
| --- | --- |
| Free play | the title at once, Start for either player with no coin |
| Training session | from power-on to the fight, player 1 choosing for both sides |
| Stage | all ten, by their names on the game's own screen |
| Readouts | the combo's figures against the health; Sol's kick: startup 3, active 14, recovery 7, the same whiffed, hit or guarded |
| Hit boxes | on the bodies and attacks, in pictures |
| Dummy | tools/check_dummy.py; guards a standing and a crouching kick; the computer attacks, guards and bursts |
| Board page | each setting where the game keeps it; a round of 99 and of 200 seconds |
| Widescreen | all ten stages, at a round's start and in the right corner |
| Side art | the title, made by --make-side-art-here |
| Online play | two copies over a fake link (50 ms, jitter, loss): 1,499 frames the same on both sides; a set of first to 3 played to its end, 3-0, 26,182 frames the same on both sides with 1,825 rollbacks |

## Not there yet

- The game's own START LEVEL screen goes up to 999. Its levels have no opponents that far (seen at 800), and after a match
  between two players there the game never ends its loading: it reads a picture from address 0. The same on the
  interpreter; not known what the board does.
- Three and four players. The board's players are controllers on the maple bus' ports A to D; the board model answers for A and
  B only, and the port gives two players' controls.
- The dummy does not turn round when player 1 gets behind it.
- Leopaldon to play as: put on a player's side he loads and stands, with the wrong colours.
