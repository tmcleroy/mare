# The House of the Dead 2 (NAOMI, set hotd2): progress

Sega's (AM1's) 1998 light-gun shooter for one or two, the engine The Typing of the Dead was built on. MAME's `hotd2` is
the USA release (epr-21585): an M2 cartridge with no 315-5881 chip, so nothing to decrypt.

## State (2026-12-22)

- The set: MAME's `hotd2` (non-merged); every cart file's CRC as MAME's and
  Flycast's lists have them (21 of 21). The non-merged zip also carries MAME's hod2bios (the BIOS this game alone runs
  on); the port does not need it.
- **Boots in C++** (no BIOS code runs), as every other game, from a cart with **no NAOMI header**: the game was out
  before the BIOS's header was settled, and its own BIOS (hod2bios's epr-21330, "NAOMIHAT Ver.1.001") copies the first
  2 MB of the cart through the ROM board's PIO port to 0x0C020000 and calls it there (its loader at 0x20000 of the
  BIOS, copied to RAM and run from there: 0x100000 halfwords from 0xA05F7008 to 0xAC020000, then CCR = 0x105 and a jump
  to 0x0C020000). game.cfg's `boot_program = 0:0x0C020000:0x200000` has the C++ boot do the same (machine/boot.cpp),
  with the header's parts (region bits, coin costs, the game's ID) as a header of zeros has them.
- **The caches**: the BIOS hands over with both caches on (CCR 0x105). The program waits out its start in busy loops
  (0x0C0BE946: ten rounds of ten 1,000,000-count loops); with the caches off, as the other games' handover has them,
  those took about 1,500 frames longer and the attract ran at a quarter of its speed. With 0x105 it boots and plays
  as with its BIOS (`NAOMICOMP_BIOS_BOOT=1` with hod2bios: the attract from frame ~700, a render a frame).
- **The MIE**: the game uploads its own program (FNV-1a BA60C198), which answers as Crazy Taxi's (Flycast's "crazy
  mode" has both): 0x13, 0x17, 0x19 and 0x31 under Crazy Taxi's numbers, as logged from the real firmware
  (`NAOMICOMP_MIE_FIRMWARE=1 NAOMICOMP_LOG_MAPLE=file`). Taken as the BIOS's, the coins never reached the game.
- **The guns**: the I/O board's analog channels, as MAME's and Flycast's hotd2 have them: player 1's gun across in
  channel 0 and down in 1, player 2's in 2 and 3 (0 to 0xFFFF over the 640 x 480 picture); the trigger is button 1
  and button 2 is the gun's sensor seeing no screen. Pulled off the screen the gun reads (0, 0) with both, and the
  game reloads. games/hotd2/src/game.cpp makes them from JvsInputs::aim (the board's pixels), set by the port
  (port/light_gun.h): the mouse (and a touch screen's touches, which SDL gives as the mouse's) is player 1's gun,
  left button the trigger, right button a reload, pointing off the picture (the black bars, past the window) off the
  screen; each player's pad's sticks move a sight (squared past a dead zone), the direction keys or d-pad at a steady
  speed, and with **Aim with the gyro** a pad's gyro; the bound Trigger and Reload buttons are buttons 1 and 2.
  **Aim sensitivity** (Game page, 0 to 10, 5 the usual) makes the sticks, keys and gyro slower or quicker, a fifth a step; not the mouse.
  Headless: `--aim FRAME:COUNT:PLAYER:X:Y` (X or Y outside the picture: off the screen).
- **Seen headless**: a coin and Start (two credits a game on a new board), the story's opening skipped with Start, four
  shots taking the six bullets to two, a shot off the screen reloading all six, a zombie hit where the gun pointed.
- **The crosshair** (Crosshair on the Game page, on in the Enhanced preset): a cross with a ring (or a small cross) where each
  gun points, player 1's red, player 2's blue (shown while player 2 plays), drawn by the port over the picture. Each goes
  180 frames after its player last aimed (3 pixels within half a second; 16, a degree and a half, with a pad's gyro alone, for hands that sway: assumed, not
  measured) or fired, and a player who has not aimed yet has none
  (runtime/gun_sight.h, tests/gun_sight_test.cpp). Crosshair size: Medium (the default) is 1.75 times what it was before the
  setting, which is Small; Large 2.5, Extra large 3.5, all fractions of the picture's height
  (NAOMICOMP_DRAW_BOXES=1 puts it in a headless run's pictures).
- Free play: the credits (0x0C9D4510, 32 bits) kept at 9 when under 2. Found from dumps with 0, 1 and 2 coins in and
  after Start (six words matched); held at 5, only this one made the attract say CREDIT(S) 5.
- Infinite lives (Cheats): player 1's lives at 0x0C3D0430 (+0x10 in each player's record of 0x100 bytes from 0x0C3D0420, which the code indexes by the player shifted left 8: player 2's at 0x0C3D0530), kept at 3 once a game has given
  them some. Found from dumps of a game played with nothing pressed (3 through the story and the first zombies, 0 at
  the continue screen); held at 3, the game went on past where the continue screen came.
- Infinite bullets (Cheats): each player's bullets at +0x24 in their record (6 loaded), kept at 6 while they play. Seen:
  both players shooting every 20 frames for 200 frames, both still at 6.
- Quick start (Game page, on in the Enhanced preset): the start's black screen shorter (the game's waits on its I/O
  board after resetting it, busy loops from 1,000,000) cut short: a native call at 0x0C0BE960, where the second reset's
  wait begins, makes the count 1 (then returns to the game's code). The attract's first picture at frame ~208 rather
  than ~294 (headless `--trace-pc`: renders by frame 300, 92 against 6). Off, nothing changes (the call returns at once).
- Two players: player 2's Start during play joins (2 credits), their gun (analog 2 and 3) shoots where it points and
  their record is the one after player 1's (seen: lives 3, bullets 6, a score). Both with infinite lives were still
  playing at frame 4400, in the mansion.
- Save states (`--state-test 2500:2700`: same after loading), rollback (`--rollback-test 4`: every frame hash as a plain
  run's over 2,560 frames) and rewind (`--rewind-test`: 0 states not as they were) all pass during play.
- Side art: the title from frame 4100 (the attract, no coins: the story's opening, then the title, the warning, the
  how-to-play).
- Sound: the driver it uploads is translated (docs/SOUND.md section 8, `tools/check_sound.sh`), since 2026-12-27.
- CPU: translated from the attract loop (5,269 blocks) and then explore runs through the game (tools/explore.sh, its
  hotd2 recipe: free play and infinite lives, two 60,000-frame games for one and one for two with random play, each
  random player's gun pointed somewhere new every 12 frames): 15,595 blocks. A 15,000-frame play run (both players,
  random play from frame 1460) went from 23,211,366 interpreted blocks (0.2% of those run) to 403, and from 29 to 40
  fps on a loaded MacBook Air. `tools/check.sh` (the interpreter against the translation, every frame) over 3,600 frames
  of two players' random play: the same (3 blocks interpreted).
- **The cabinet's buttons only**: the game is given Start, the trigger and the sensor bit and nothing else (a pad's
  other buttons and its directions, which move the sight, never reach it). An explore run with random sticks and
  buttons on them ended in the test menu's memory test (below); how it got there was not found.
- **The test menu** (the game's own copy of the NAOMI TEST MODE, with its GAME TEST MODE): it works with the test and
  service switches. Its memory test writes patterns over all of RAM, its own code included, putting each word back
  (on the board it runs from the cache, so its own code read back meanwhile is as it was; here the interpreter read
  the pattern as code and stopped on an illegal instruction). The three test routines (bytes, words, longs:
  0x0C0891F0, 0x0C089248, 0x0C0892B4) now pass at once, as the board's own memory does: IC29 says GOOD; IC34 then
  says CHECK and stays there (another test, not looked into).
- **Board page** (as Crazy Taxi's: each "As the board is set" or a choice, held in the game's copy of the board's
  settings, never written to the board's memory): GAME DIFFICULTY, LIFE SETTING (the torches a game begins with and the
  most) and BLOOD COLOR from the test menu's GAME ASSIGNMENTS page. Found from that page's code (0x0C0A5A90: its
  working copy 0x0C9BF5F0.. compared with the game's 0x0C3D1098 +4, +6, +7 and written back) and its tables of names
  and lives. The copy starts "bU" once read from the board (frame ~900; a new board: Normal, 3 lives at most 5,
  green). A game takes them as it begins (0x0C067340 copies them to 0x0C3D07DC, 07E0 and 07E4), so a change counts
  from the next game. Seen: Lives "1, at most 3", Very hard and no blood gave 1 torch, the difficulty 4 and lives 1/3
  in the game's copies, and the continue screen soon after.
- **Straight to the title** (Game page, on in Enhanced): what the game shows is 0x0C3D07B4 (9 the story's opening, 3
  the title, 1 the warning, 8 how to play: found from attract dumps), and its sequencer (0x0C089060) takes the next
  asked for at 0x0C40374C (-1 none). With the switch on, the opening as the board starts (before frame 1200) asks for
  the title, as the opening's end does: the title at frame 500 (headless), where the opening ran to frame 3900.
- **Widescreen** (`video_wide_*` in game.cfg): the world's models are tested against the screen inside the library's
  draws by the same instructions as Zombie Revenge's (three draws: 0x0C0C2444, 0x0C0C2F04, 0x0C0C4F6C, found by
  their bytes); a render with 100 solid pieces or more is shown wide (play 1,500, the title 570). The HUD (the bullets
  and torches) is at 1/w 1, moved to the edges with "HUD at the edges"; the lines of text at 1.0001 stay where they
  are; the title's logo, also at 1, is kept whole by video_wide_centre (150 0 600 300), and the credits' number by
  video_wide_middle 110. The guns aim at the board's picture only: the mouse maps through the wide picture to the
  board's pixels, and pointing at the world past the board's edges is neither a shot nor off the screen
  (JvsInputs::kAimNoShot), as the game cannot be told of it. Seen (software renderer, 854 x 480): both players' HUD at
  the edges in play with more of the street each side, the title whole, the story's scenes wide (their black bands stay
  the board's width). With widescreen on, the frame hashes differ from off from frame 334, as in the other NL games:
  the model test writes the wide screen into the draw's own stack. Flycast's widescreen cheat (a
  projection constant) is not used: it widens the game's own view, so the guns would hit off where they point.
- **Online co-op**: a player's controls online are 16 bits a frame, and the guns' 640 x 480 places would need 19
  more. Where a gun points goes as a move a frame in the bits a gun game has no use for (runtime/gun_aim.h: a flag,
  then across and down each a sign and one of 16 sizes, 0 to 181 pixels, never past the target: the screen across in
  6 frames at most); each side makes both guns of them in the game's own code, and the sight is kept in
  JvsInputs::aim, which the board's state has, so rollback and saved states keep it. The netplay code and its packets
  are unchanged. The trigger pulled off the screen goes as a reload. `tools/check_online.sh` (two copies, packets late
  and lost, random play and random aim): 2,999 frames the same on both sides, 202 rollbacks.

## Not there yet

- The test menu's IC34 memory test stays at CHECK; the C++ sound driver for its build; a window, sound, a real gun, a
  touch screen and a gyro not tried (headless only); online co-op not played over the internet by people.
