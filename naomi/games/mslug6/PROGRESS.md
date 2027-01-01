# Metal Slug 6 (Atomiswave, set mslug6): progress

SNK Playmore's 2006 run-and-gun, the sixth Metal Slug, on Sammy's Atomiswave (published by Sega).

## State (2026-12-22)

- The set: MAME's `mslug6`, every
  file's CRC and SHA-1 as MAME's `dc_atomiswave.cpp` lists them. The cart is the later FMEM/MROM kind: 0xC000000 bytes
  of ROM space, the fourth mask ROM at 0xA000000 (the board's bank select, already in machine/aw_cart.h). Its key is
  worked out at load as for the other Atomiswave games; nothing in the toolkit needed changing.
- Boots in C++ with no BIOS code run: Now Loading, the warning, the SEGA logo, the title, the attract show (two plays),
  the mode select (Easy or Hard), the soldier select, the missions.
- Sound: the driver it uploads is translated (docs/SOUND.md section 8, `tools/check_sound.sh`), since 2026-12-27.
- Seen headless only (the software renderer, on the other Mac); nobody has played it, listened to it, or seen it in a
  window or with the GPU renderer.

| Feature | How it was seen |
| --- | --- |
| Free play | the credits 0 while the game loads, then 1, 2, 3 (frames 1003-1017), and 3 again after each Start |
| Straight to the title | the title at frame 1100 instead of 2200, no warning |
| Start at mission 2-5 | the mission byte 1-4 from the game's start, a picture of each mission (swamp village, the Chinese town, the bridge, the cliffs) |
| Infinite lives | 1UP=2 kept through the deaths that took a plain run's to 0 (the same inputs) |
| Infinite grenades, ammo, time, invincibility | the developers' switch word with the bits, grenades 10 and the clock 60 over 6000 frames of play |
| Board: soldiers 5 | 1UP=4 as a game begins |
| Two players | player 2's Start in a game brings their soldier select over the HUD, the credits kept at 3 |
| Save states, rollback | --state-test 5000:5300 "same after loading"; --rollback-test 4 over 300 frames of play the same hashes as a plain run from the same state |
| Translation | 22,364 blocks (the boot, the attract show and all five missions); check.sh: 5600 frames the same, 987 blocks interpreted |

Free play waits for the game to finish loading (kRunning): coins dropped while it loads are all counted later (it
began with 12 credits).

## Facts found

All in src/mslug6.h, each with how it was found. In short:

- The credits shown: 0x8C386904 (16 bits, a copy at +4).
- The developers' switches, 0x8C386938 (32 bits, 0 on a board, cleared as the game starts): every test of it in the
  program was listed (56 places) and the bits read off: 0x80 the soldiers can't be hurt, 0x400 grenades (and a vehicle's
  cannon shells) not used up, 0x800 a weapon's ammunition not used up, 0x100000 the mission's clock stopped. Each was
  set by hand over a run and seen to do it (the clock at 60, grenades thrown every 400 frames and the count at 10, lives
  at 2 under fire). The other bits it tests (0x01, 0x10000, 0x20000, 0x40000000 and more) were not tried.
- The warning at each start is a loop counting 600 frames on the stack (0x8C0CF358 each pass).
- The game's settings while it runs: 0x8C2EF834 the soldiers a game begins with (HERO), 0x8C2EF835 continue, 0x8C2EF836
  the level (0-7), copied from the saved record at each start.
- Each player's record from 0x8C3D3AF0 (0x100 each): +0x17 the soldiers in stock (as the HUD's 1UP=), +0x1F the
  grenades, +0xE the weapon's ammunition, +0x16 0 for a player in the game.
- The mission 0x8C3FB93A (0-4) and its part 0x8C3FB93B, set by 0x8C06B6CC; a new game calls it with 0 (from 0x8C0694C4),
  the attract show with 6 and 7, a mission's end with the next. The mission's clock 0x8C3FB939 (BCD).

## Not there yet

- Widescreen: tried with the picture wide while a game is on (video_wide_scene on kRunning 2): the backgrounds are drawn
  only a little past the board's edges, in layers of different widths, with black beyond and at the top and bottom.
  Showing more would mean the game drawing more of each layer; not started.
- Hit boxes: the game's collision tests are not found yet.
- A custom soundtrack, the parts of a mission (checkpoints) as a choice, the Easy mode's weapon stock as a cheat.
