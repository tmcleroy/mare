# The King of Fighters Neowave (Atomiswave, set kofnw): progress

SNK Playmore's 2004 fighter, its first on Sammy's Atomiswave. The match is The King of Fighters 2002's own program carried
over from the Neo Geo: a fighter's record, its bits and its boxes are laid out as they are there.

## State (2026-12-25)

- The set: MAME's `kofnw`, every file's CRC as MAME's `dc_atomiswave.cpp` lists them. Its key is worked out at load as for the other
  Atomiswave games; nothing in the toolkit needed changing.
- Boots in C++ with no BIOS code run: "Now Loading" for some 2,000 frames, the logos (Sammy, Atomiswave, AW-NET, SNK
  Playmore), the opening, the title, the attract show; the modes' choice, the character select, the order's screen, the
  matches, the winner's screen, the next opponent, the continue screen, the game over.
- Sound: the driver it uploads is translated (docs/SOUND.md section 8, `tools/check_sound.sh`), since 2026-12-27.
- Seen headless only (the software renderer); nobody has played it, listened to it, or seen it in a window or with the
  GPU renderer.
- CPU: translated (block_list: 39,904 blocks, from the attract loop, the test menu, versus, games against the computer to the end of a run, the whole cast and training; on two
  fresh seeds of 20,000 frames 36,381 of 20 billion blocks went to the interpreter).
- Checks: tools/check.sh over the first 1,600 frames, and over 6,500 of a random match and of a random training session: interpreter and
  translated code the same. tools/check_rewrites.sh, tools/check_dummy.py, a save state in a training session and tools/check_online.sh (1,495 frames)
  passed on the build with the last hit box change.

## Facts found

All in src/kofnw.h. How:

- **The fighters.** KOF 2002's record is known from the Neo Geo port's work (neogecomp): the health, the stun and the guard, the
  bits of what a fighter is doing, the boxes. The same values were looked for in dumps of a match and the record found whole,
  0x208 bytes a side at 0x8C3A7D74, the words in the SH-4's order. Each field was then seen to do here what it does there.
- **Where the game is.** Logs of the bytes round 0x8C3AA440 from Start to a match's end: the select, the modes, the picks, the order,
  the controls given, the round decided, how many of each team are beaten.
- **The order's screen** counts its time in a task of its own, found by its routine (kOrderTimer), as its place changes.
- **The stage** is chosen as the order's screen does; written there, all eight were seen. The names on the Stage row are ours.
- **The gauge.** Each mode holds its own number of stocks, in a table the game reads with each member's mode (0x8C03EAF0): Super Cancel
  3, Guard Break 2, MAX2 1. More than that breaks the other side's number on the screen.
- **The boxes** are KOF 2002's (kinds 1 to 9 can be hit, 10 and 11 guard, 58 and up what is thrown), given by the game to its hit test
  at 0x8C085BDE, where they are read. The attack's bit goes once it has landed.
- **The board's settings**: stepping each in the test menu, then the copy the game reads while it runs.
- **The characters by number**: the select's 36, and past them those KOF 2002 had. Written into the picks each was seen to fight;
  0x29 to 0x2D are nobody.

## How each feature was seen (headless)

| Feature | How it was seen |
| --- | --- |
| Free play | the credits kept, a Start takes one |
| Online play | tools/check_online.sh: 2,398 frames the same; a first-to-3 set to its end (1-3), 49,515 frames the same on both sides, 3,742 rollbacks |
| Training session | from Start to the fight with one button pressed again and again, player 1 choosing for both sides, the clocks standing |
| Start over | all six places in pictures |
| Gauge refills | in all three modes, both sides at once: spent, it is back the frame after, at the mode's own number |
| The dummy | tools/check_dummy.py: every line |
| Hit boxes | on the bodies, attacks, throws, the pushing bodies and Athena's ball, in pictures. The Neo Geo's picture is shown 8 lines down here, so the boxes are too |
| Readouts, frame data, widescreen | 819 frames' hashes the same with all of it on and with none |
| Hidden characters | each of the ten chosen with E held, and in a match |
| Widescreen | a match at the middle and both ends, hits, a K.O.; the select and the order's screen stay 4:3 in the middle |
| Board page | each setting read in the game's own copy |

## Not there yet

- Omega Rugal's colours are wrong, and some portraits are another's: the game never finished them (it does not show these characters).
- Frame data does not take out the freeze as a hit lands, so a move that hits can read a few frames long.
- Leaving the board's test menu by EXIT stops the game: its program ends there in an endless loop, and a real board's
  watchdog starts it again. The toolkit has no watchdog, so for now it is for the player to reset. The other Atomiswave games may do the same.
- How far the Winning limit goes was not played out.
