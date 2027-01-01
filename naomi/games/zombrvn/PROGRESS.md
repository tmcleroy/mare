# Zombie Revenge (NAOMI, M2 cartridge, set zombrvn: Rev A): progress

Sega's (AM1's) 1999 beat-'em-up for one or two players, a spin-off of The House of the Dead. Started 2026-12-08.

## State (2026-12-08)

- The M2 board's 315-5881: the game checks the chip once, at about frame 1560 (and again each frame until it passes):
  it puts 36 bytes of cipher text from the program ROM (0xFEACC; RAM 0x0C11EACC, the program is the ROM at 0x0C020000)
  into the board's RAM, then reads them back with subkey 7531 and compares the 32 bytes it gets with the 32 bytes just
  before them in the ROM (0xFEAA8). Without the key it waits there for ever (a black screen). The stream is short: its
  header (0x0700) is not the longest length's that `m2_samples`' long form checked for, so the form has a `:-` ending
  now that leaves the header out (runtime/romset.cpp) and checks the eight plain words instead (14 bits each). Exactly
  one key passes, MAME's; it is never stored. The game reads no other stream in the attract or play seen so far.
- The MIE: the game uploads its own program (hash AC6F497E), as Crazy Taxi does, but this one keeps the BIOS's request
  numbers and replies, with three changes logged from the real firmware (NAOMICOMP_MIE_FIRMWARE=1
  NAOMICOMP_LOG_MAPLE=file): 0x19 sends the periodic request (as Crazy Taxi's does), one JVS message's reply (0x17)
  and the poll's status word (0x15) carry the request's tag byte, and the poll never raises the coin flag; 0x31's last
  word is 0. machine/mie_native.cpp's `kOwnBiosNumbers`. Without it the game set up its I/O board but took no coins.
  The C++ MIE's log now matches the firmware's but for the firmware's "send again" answers and their timing.
- Boots in C++ (no BIOS) through the title, the parental advisory, the U.D.S. story, the demo and How to Operate, the
  character select, the mail, the episode title and play.
- Free play: the credits at 0x0C7C4B58 (32 bits), kept at 9 when under 2. Found from dumps at 0, 1, 3 coins (24 words
  matched); set to 7, only this one made the attract's CREDIT(S) say 7.
- Controls (games/zombrvn/src/game.cpp): each cabinet stick is analog, two of the I/O board's channels (player 1: 0 up
  and down, 1 left and right; player 2: 4 and 5), 0x8000 in the middle, up and left toward 0xFF00 (MAME's
  PORT_REVERSE); the game reads no direction bits in play. The direction bits push it all the way; player 1's pad's
  left stick as far as it is pushed. Checked headless from a state in play: right, left, up (away) and down each move
  the player that way.
- Buttons, as the panel's labels (How to Operate) and Flycast's call them: 1 = L (physical attacks: Punch), 2 = R
  (shoot: Gun), 3 = G. The attract never says what G does; pressed in play it showed a lock-on ring. Named "G button"
  until it is known.
- Translated: the block list is from one run (attract, free play, both players' random play to frame 9,000); another
  seed 99.996% native; `tools/check.sh` 7,000 frames the same as the interpreter (2,261 blocks interpreted).
- Save states: `--state-test` the same over the key's first use (1500:1900) and over play with shots (4300:4500).
- Sound: the driver it uploads is translated (docs/SOUND.md section 8, `tools/check_sound.sh`), since 2026-12-27.
  Not listened to.
- Widescreen (docs/VIDEO.md, "The 3D games"): a render with 100 solid pieces or more is wide, but for the choice of a
  fighter (0x0C38E4D4: 3 there, 5 in play, 1 in the opening's demos).
- Side art: the title at frame 1950 (the blinking credit lines left out).
- Nothing played by hand or seen in a window yet.

## Finding things

- Start = 0x8000, button 1 (punch) = 0x0200, 2 (gun) = 0x0100, 3 (G) = 0x0080; up 0x2000, down 0x1000, left 0x0800,
  right 0x0400 (made into the analog channels). tools/explore.sh's recipe: free play, Start at 2600 (the character
  select picks Stick Breitling when its clock runs out, about 3500), Start at 3900 and 4100 (skip the mail and the
  episode title), play from about 4300.
- The test menu ("LOADING TEST MODE NOW...") needs the BIOS's menu, which the C++ boot does not have.

## Next

1. Hand play with a pad and a keyboard: the stick's dead zone, the two players.
2. What G does; the board's settings in the menu; player 2's pad's own analog stick (the toolkit has player 1's axes
   only).
3. Training-like aids (infinite health, start at an area), online for two.
4. Replays and online keep only buttons: a stick's analog value is not in them (the direction bits are, and give full
   tilt).
