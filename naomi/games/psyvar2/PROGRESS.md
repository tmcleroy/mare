# Psyvariar 2 (NAOMI, GD-ROM, set psyvar2: Japan, GDL-0024): progress

Success and Skonec's 2003 shooter, made for a monitor on its side as Ikaruga is. One player. Everything below was seen headless;
nobody has played it by hand, listened to it, or seen it in a window or with the GPU renderer.

## State (2026-12-25)

- The set: MAME's `psyvar2`, the disc's SHA-1 as MAME lists it. The board's DIMM, the GD-ROM and its PIC key as Ikaruga's. Its test menu
  says USA.
- One thing was new in the machine: the program runs over the word 0x0000, which is no instruction Hitachi's manual has, and
  goes on. It goes by as a nop (machine/sh4.cpp, tests/sh4_test.cpp).
- Boots in C++ (no BIOS) through the notice (600 frames), the logos, the story, the title and the attract show; the character
  select, the areas, their bosses, the continue screen, the game over, the ranking.
- Picture: level 1 at the board (`video_source = board`), `rotate = 270`.
- Sound: the driver it uploads is translated (docs/SOUND.md section 8, `tools/check_sound.sh`), since 2026-12-27.
- CPU: translated (block_list: 37,272 blocks, from the attract loop, the test menu, random games and games begun in each area on each course; on two fresh
  seeds of 20,000 frames 114,454 of 16.5 billion blocks went to the interpreter).
- Checks: tools/check.sh over the first 1,600 frames, and over 6,500 of random play from areas 0 and 4: interpreter and translated code
  the same. tools/check_rewrites.sh passed (random play in place of a training session). A save state (2,000 to 2,500) and --rollback-test 4 over 2,600
  frames: the same. For the 0x0000 change, tools/check.sh on Ikaruga and NeoGeo Battle Coliseum: the same over 1,600 frames.

## Facts found

All in src/psyvar2.h, each with how it was found. Besides:

- **The credits** are the BIOS library's count at 0x0C3D9614. The word at 0x0C2716A6 shows the same numbers and was used
  first: it is the coin counter in the I/O board's reply, so each poll, and Newest controls, put it back, and the game went to its
  story as if no coin was in. tools/check_newest_controls.sh found it.
- **An area's course** (A, B, C) is picked as areas 1 to 3 begin (0x8C087374), by the machine's level against two of the area's own;
  the other areas' two are past any level.
- **The board's settings** are read once, as the game starts, into its own object, and each game begins from those.
- **The music** starts at 0x8C041AC4. ADXT_StartFname, which Under Defeat and Border Down use, is in the program and never called.
- **Hits** are circles in the picture's plane: the machine is hit when its middle is in another's circle, and buzzes when the two
  circles touch.

## How each feature was seen (headless)

| Feature | How it was seen |
| --- | --- |
| Free play | nine credits kept, a Start takes one |
| Straight to the title | the title by frame 700, where it came up after about 1,750 |
| Start at area, course, level | areas 1, 3 and 6 with their names and scenery; 1-A, 1-B and 1-C chosen, and 1-C by the level; levels up to 200 |
| Straight to the boss | areas 1 and 4: stopped as the boss's music starts, the boss coming in. An idle machine that can't be hit reaches each area's boss: frames from the area's start 6,600 (0), 3,200 (1), 3,400 (2), 3,700 (3), 4,400 (4), 6,900 (5); area 6 begins at its boss |
| Can't be hit, infinite ships and bombs | 44,500 frames through areas 0 to 4 |
| Roll with one button | the machine rolls while it is held |
| Hit boxes | on slow bullets, enemies and the machine; the shots' circles are at their tails, where the game has them |
| Input display, hit boxes | 2,600 frames' hashes the same with both on and off |
| Board page | the ships, the bombs and the difficulty in the game's record; the continue screen there or not |
| Custom soundtrack | the songs asked for from the select to every area's boss; only the voices 56 and 57 loop |
| One frame less, Draw at once, Newest controls | their two tools (docs/LATENCY.md) |

## Not there yet

- No online play: the game is for one player.
- The ending and the staff roll have not been seen.
