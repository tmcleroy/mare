# Crazy Taxi (NAOMI, M2 cartridge, set crzytaxi): progress

Sega's (Hitmaker's) 1999 driving game. Started 2026-12-05.

## State (2026-12-05)

- The M2 board's 315-5881: the game deciphers one stream, subkey 0219, from the board's RAM, which it fills from
  0x3FF000 in the ROMs; the stream is the cartridge's own header ("NAOMI ... SEGA ENTERPRISES,LTD. ... CRAZY TAXI"),
  which is in the ROMs in plain at 0. One stream's header word leaves about 15,000 keys, so `m2_samples` takes its
  longer form (`3FF000:0219:0:4`): the header word and the next four words, whose top 14 bits must be the plain
  header's (machine/m2_cart.h, runtime/romset.cpp). Exactly one key passes, MAME's; it is never stored.
- The MIE: the game uploads its own program into it, not the BIOS library's, with the requests under other numbers
  (docs/NATIVE.md); the C++ MIE answers it (`MieNative::OwnProgram`), the same as the firmware reply for reply.
  Without that the game never set up its I/O board and took no coins.
- Boots in C++ (no BIOS) through the warning, SEGA, the attract (demo drives, How to Play), the driver select and play.
- Free play: the credits at 0x0C2BDDC8 (32 bits), kept at 9 when under 2. Found from dumps at 0, 1, 3 coins; set to 7,
  the attract showed CREDIT(S) 7. The game takes a coin off the board itself (JVS 0x30) when one goes in.
- Controls (games/crzytaxi/src/game.cpp): the cabinet's wheel is analog channel 0 (0x8000 ahead, less to the left),
  the accelerator channel 1, the brake channel 2 (0 up, 0xFF00 down), the gear shift the stick's up (Drive) and down
  (Reverse) bits. Made from the player's: the left stick as the wheel, the triggers as the pedals as far as pressed;
  buttons 1-4 Gas, Brake, Drive, Reverse (game.cfg `pad_buttons` puts them on the right trigger, the left trigger and
  the shoulders); left and right on keys or a d-pad turn the wheel a step a frame (full lock in 8 frames). The stick's
  up and down do nothing, so steering never puts it in reverse. Checked headless: gas drives, left turns left.
- Translated: the block list is from one run (attract, free play, the driver select, random driving); 99.99% native on
  another seed; `tools/check.sh` 7,000 frames the same as the interpreter (5 blocks interpreted).
- The board's settings (the menu's Board page): start time, time difficulty and game difficulty, held in the game's own
  copy at 0x0C22C00D while one is chosen; "As the board is set" puts the board's own back. Found by stepping each in the
  test menu. Start time held at 70 starts a game with 70 seconds where 50 was set.
- The game's test mode: it sets the I/O board up again, so a message to every board ends the MIE's periodic request, as
  the firmware does (machine/mie_native.cpp). Headless `--switch` presses the test switch on the I/O board's byte too.
- The practice point's replay keeps the stick and the triggers, so a drive replays as it was driven.
- Save states: `--state-test` the same over start-up (100:400, through the I/O board's set-up) and driving
  (3500:3510 with presses). With `--random` windows differ: its generator is not in the state, not the game.
- Widescreen (docs/VIDEO.md, "The 3D games"): wide by the mode byte at 0x0C288B64 (1 driving, 3 the opening's demos).
- Sound: the driver it uploads is translated (docs/SOUND.md section 8, `tools/check_sound.sh`), since 2026-12-27.
  Not listened to.
- Nothing played by hand yet; one windowed run of the game program (drives, GPU picture fine).

- Steering (runtime/steering.h): Arcade is the wheel as before, value for value (`--frame-hash` the same as main over
  3,600 frames of driving with the d-pad and random play); Smooth and Firm shape the stick and ramp the d-pad.
- Cheats (2026-12-22): the drive's record at 0x0C288C38 (+0 state, 1 driving; +4 a fare in; +12 the clock in frames;
  +16 seconds still to add; +20 fares done; +28 the fare's distance; +44 the fare in cents, as FARE shows it; +68 the
  fare's clock in frames; +76 and +80 the Normal and Speedy limits). The routine at 0x0C02CF2A takes a frame off both
  clocks each frame (0x0C02CF32, 0x0C02CF7A); Infinite time and Patient fares give it back before it runs. Checked
  headless: 66 seconds and the fare's 46 held over 25 seconds of standing.
- The money (a drop-off driven headless: from the start's first fare, gas held straight up the road reaches its stop,
  "Cable car stop TOP", at about frame 4480): +32 is the TOTAL EARNED in cents, +36 the drop-off's pay on its way there,
  the fare's meter at 0x0C2A5F98 (fare, tips, and 10 cents a frame the fare had left, +40). 16640 -> 44270 at the
  Speedy, +36 44270 at 4617, +32 44270 at 4629. Fare pay multiplies +36 the frame it appears (10 times: $4,427.00).
- Start with 99 seconds: +8 counts the drive's frames, 0 from the record's start (where the clock is set) until the
  drive begins; the clock is set to 99 seconds then.

## Finding things

- Start = 0x8000, gas (button 1) = 0x0200, left = 0x0800, right = 0x0400. tools/explore.sh's recipe: free play, Start
  at 1600, gas at 2000-3200 (the course, the driver, the start), driving from about 3300.

## Next

1. Hand play with a pad and a keyboard: the wheel's feel (dead zone, the keys' step), the pedals.
2. Side art, the lamps (JVS 0x32 each frame: the start lamp).
3. What level 1 at the board misses in a 3D game.
4. Online keeps only buttons: a stick's or trigger's analog value is not sent.
