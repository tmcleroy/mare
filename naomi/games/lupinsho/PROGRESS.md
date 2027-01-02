# Lupin the Third: The Shooting (NAOMI GD-ROM, set lupinsho): progress

WOW Entertainment's and Eighting's 2001 light-gun shooter for one or two, published by Sega: short missions, each with its
own aim. Not The Typing, a later game on the same board.

## State (2027-01-02)

- **The set**: MAME's `lupinsho` (Rev A, GDS-0018A): the disc's SHA-1 and the security chip's CRC are MAME's.
- **Boots in C++**, with nothing of the boot added for it.
- **The I/O board**: the game polls with request 0x33 and sends the cabinet's lamps (32 01 00) along with it, every frame.
  The C++ MIE left that message out, and neither coins nor Start reached the game. Now it goes to the board joined with the
  frame's question, as the real firmware sends it (machine/mie_native.cpp, tests/mie_reply_test.cpp, docs/NATIVE.md).
  Beside the firmware (`NAOMICOMP_MIE_SHADOW=1`, 2,420 frames, two coins and Start) lamps, switches and coins agree; 16
  replies differ: the headers of answers to settings writes, before the game's play, and the coin flag's time in 6 polls.
- **The guns**: analog channels 0 to 3, the trigger button 1, button 2 the sensor that sees no screen (a reload), as The
  House of the Dead 2's (runtime/gun_cabinet.h, which both use). The game maps the channels by its own gun adjustment
  (GUN ADJUSTMENT in its test menu: 6 bytes a player at 0x0CB67DC4), so the port puts that mapping backwards
  (src/game.cpp, `Adjusted`): a gun hits where the sight is on a new board and on an adjusted one. Measured over a grid of
  shots: a slope of 0.997 across and 1.006 down.
- **Free play**: the credits at 0x0CB69FF8 (32 bits), kept at 9 when under 2.
- **Straight to the title**: the script's waits (0x0CA4F40C) cut short through the warning and the logos, then a credit
  seen as the opening film begins, which brings the title as a coin there does (taken back at once with no free play).
  The title at about frame 760.
- **Board page**: GAME DIFFICULTY (0x0CB67DBC, 1 to 8) and LIFE (+3, 3 to 8), found by changing them in the test menu. Seen: a
  game begun with the hearts chosen. The difficulty is put in the same block; how much harder a mission is was not measured.
- **Cheats**: infinite hearts (0x0CA4C8B0, a float a player) and infinite bullets (0x0CA4C830, up to 0x0CA4C840's).
- RAM is written only while the game's own program is there (its test menu is another, loaded over it).
- **Widescreen**: in the missions and the demonstrations of play; the title, the story's pictures, how to play and the
  results stay 4:3. The HUD goes to the edges or stays. Shot marks, danger marks, the driving mission's wheels and a hit
  player stay where the board has them, since they go with the aim; a hit player's picture ends where the board's picture
  did. Seen headless: every mission, both endings and the name entry. In the helicopter's mission the road and a house end a few columns short of the picture's left edge.
- **Side art**: the attract's title, frame 7000, without its text lines.
- **Save states, rollback, rewind**: the same after loading (2900 to 3100); every hash as a plain run's over 3,300 frames
  with four frames run again each frame; 195 states gone back through, none different. In a mission, both players shooting.
- **Online**: two copies, late and lost packets, both players in mission 1: 3,595 frames the same (190 rollbacks).
- **Input latency**: One frame less and Draw at once are right for every picture of a mission (900 of 900, 899 of 899). As a
  load begins the next picture can show a few frames early and the board's last one come back until the load ends (3 places
  in 1,798 pictures from the title on). Newest controls gives the trigger one frame (every picture of 2,754 drawn the same;
  in RAM, 46 words of timers and spent stack differ). Start at the title comes two frames sooner.
- **Played to its end** headless, two players with infinite hearts: every mission (about 53,000 frames), the last one won by
  the trigger as its count reaches zero, the bomb hit with one shot for the good ending and its staff roll (no block
  interpreted to there), and missed for the other. The continue screen, the end of a game and the name entry as well.
- **Sound**: `tools/check_sound.sh`, 3,600 frames into a mission: sound RAM, the AICA and every sample the same translated and
  interpreted.
- **Translated**, measured with hands exploring never had (attract 20,000 frames; one player 60,000; two players 60,000): every
  one of the SH-4's 44,318,757,847 blocks; 99.9961 %, 99.9926 % and 99.9894 % of the sound ARM7's instructions.
  `tools/check.sh`: 6,000 frames, two players shooting, the same translated and interpreted. The 35 blocks of the list that
  have no translation are the test menu's.
