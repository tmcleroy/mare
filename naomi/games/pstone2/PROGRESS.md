# Power Stone 2 (NAOMI, M2 cartridge, set pstone2): progress

Capcom's 2000 four-fighter brawler, the sequel to Power Stone. Started 2026-12-22.

## State (2026-12-22)

- The set is MAME's `pstone2` (841-0008: epr-23127 and ten 8 MB mask ROMs from 0x800000). The program's header says
  POWER STONE 2 JAPAN; the board boots it as USA (Apr 05 2000).
- The 315-5881's key is never stored: it is found at load, as Project Justice's (machine/m2_cart.h), from two of the
  game's streams (`m2_samples` in game.cfg: 0x2785E20 with subkey 4A65 and 0x154BDC0 with AD8C, the game's first
  reads at frames 741 and 756). The two give one key.
- Boots in C++ (no BIOS) through the Capcom logo, the opening (an airship in a storm), the title, the player select (12
  characters), the stage select (a map both players move a token on, picked by itself when its clock runs out) and the
  battles: four fighters at once, the players' and the computer's. One player against three, or two players with two of
  the computer's players: "TWO WILL SURVIVE!" (the battle ends when two are left). A second player joining during the
  player select brings "COOPERATE AND CONQUER! PREPARE FOR VERSUS BATTLE!" first (about 15 seconds).
- Translated: the block list is from the attract, free play and the first battle (16,539 blocks; 45,288 since 2026-12-29, with many battles: 99.9997 % of the SH-4's instructions or more); none interpreted over
  7,000 frames of that.
- Free play: the coin library's credits at 0x0C6F1DA0 (32 bits, docs/BIOS.md's state + 0x10), kept at 9 when under 2.
  The title then shows CREDIT(S) 9 and Start takes the player select (checked from power on).
- **Training page** (src/pstone2.h, src/game.cpp): Start (both players in, each choosing a character, then the stage the
  game picks), every fighter's health kept (Health refills: after a moment or at once, held above 300 of 1000 meanwhile, so
  nobody is knocked out and the battle goes on), the computer's two fighters standing still (each fighter's computer
  byte, +0x379C, written 0: nobody plays them), an input display and a damage readout (hits less than a second apart as
  one combo; the game has no "being hit" state known here).
- **Dummy page** (runtime/dummy.h): player 2 stands, jumps, records and replays (three slots, Coin keys), or is played
  by the game (its computer byte written 1: it plays as ENEMY and goes for player 1), at the board's difficulty or a CPU
  difficulty of 1 to 8. Recordings are played as held (a 3D arena: no side to turn them for). The game has no guard
  or crouch, so the page has no Guards row and Dummy does no
  Crouches (DummyOptions guards and wayNames; a Crouches from elsewhere, online, stands). The answers after a hit are
  there (shared) but do nothing here: no state of being hit is known.
- **Board page**: Difficulty (1-8) and Damage level (1-4) in the block the game reads in play (0x0C3C640D/0x0C3C640E,
  with their copies at 0x0C3C59CF/0x0C3C59D0). **Cheats**: Pride and Mel (HIDDEN CHAR at 0x0C3C65EA and its copy
  0x0C3C6412 set to 2).
- A battle has no time limit: 7,800 frames of one ran with no end (the stage moves on to its next part by itself, the GO
  arrows). The Infinite time row of the first version held a bookkeeping timer (below) and is gone.
- Buttons: Shot 1 punches, Shot 2 jumps (player 1's height went to 332 and back), Shot 3 kicks. The dummy's Jumps presses
  Shot 2 every 61 frames (up only walks): off the floor 4 frames after a press, back on it 48 or so later.
  tools/check_dummy.py passes every line, a Crouches from elsewhere standing.
- Checked headless (2026-12-22): the session from power on to the battle (both players in, both chosen, the stage
  select, the fight); over 1,800 frames of random play in it no fighter's health went under 850;
  the damage readout's lines (50, 2 hits 45, best 59) and the input display's, by NAOMICOMP_PRINT_HUD.
- **Hit boxes page**: each fighter's cylinder (blue), its attacks (red), and what else can hit (orange: thrown things,
  shots, explosions), but not a box as wide as the arena (the airship has one below its deck). Seen lined up on two
  stages; the crates and barrels that can be hit are not drawn.
- With Health refills on, a state loaded goes on differently by a refill's moment: when each fighter was last hit is
  not in the state (without it, --state-test is the same).
- Save states: `--state-test 8100:8300` the same after loading, in a training session's battle. `--rollback-test 2`
  gives the plain run's frame hash over 300 frames of random play in a battle.
- Widescreen: the 3D games' settings (`video_wide_piece_depth`, `video_wide_scene_solid`, `video_wide_bands`): the
  stage goes on to the wide picture's edges, the HUD where the board has it. A few of the stage's farthest pieces at the
  wide picture's top corners are not sent (the game's own culling, not widened).
- Side art: the title at frame 4400 from the power on, without its CREDIT(S) line.

## RAM (src/pstone2.h)

- 0x0C29B234 a minute of frames for the bookkeeping (16 bits): 0C024648 counts it down and at 0 sets it to 3600 again
  and adds one to the play minutes at 0x0C3C6398. No battle clock (see above).
- 0x0C29B238 players in (bits), 0x0C29B239 still choosing on the player select (bits), 0x0C29B23B chosen (bits),
  0x0C29B23D the players in the battle (0 until its stage is set up).
- 0x0C29B240 the four fighters' characters (32 bits each; -1 not chosen): the test menu's debug order, FOKKER (Falcon) 0,
  RYOUMA 1, WANTAN 2, JACK 3, GUNROK 4, GARUDA 5, AYAME 6, ROUAGE 7, PITO (Pete) 8, GURMAN 9, JULIA 10, KID (Accel) 11.
- What is tested for a hit: found back from a punch's damage (0x0C068A3E). 0x0C05B082 goes through two lists made anew each
  step, for four parts of the arena: what can hit (0x0C37CB20, counts 0x0C37F0A0) and what can be hit (0x0C37F0B0, counts
  0x0C381630), and tests each pair by shape (0x0C05AC08: balls, boxes square to the arena, upright cylinders). A
  fighter is a cylinder, its attack a ball, in the list for just the frames it can hit. src/pstone2.h has the layout.
- The fight is on while a fighter is in the list of what can be hit: none from the opening's first shot, all four from the
  frame the players have their controls (5,877 and 6,040 on two stages). The byte at 0x0C2F5E82, used for this before,
  stayed 0 through a fight on the airship and turned 1 nine seconds into the other.
- The camera: four alike, 0x2F8 bytes apart; player 1's view at 0x0C3C4B98, the picture's distance (640) at 0x0C3C4B84.
- 0x0C3B5E80 the fighters, 0x3938 bytes each, in slot order: +0xA0 the slot (1-4), +0xA4 where it stands (x, height, z
  floats; copies at +0x110, +0x1E8 and +0x208), +0x1A4 the slot's bit, +0x1DC health (float, 1000 full), +0x379C played
  by the computer (byte: the only byte alike in the computer's five records of two dumps and unlike in the players'
  three).
- 0x0C3C6384 the board's settings (game id BBJ0, then 12 bytes checked at 0C024A28; per-region defaults at 0C1AAD70), the
  game's copy at 0x0C3C63F8, made into 0x0C3C6408.. (region, sound, demo sound, ?, continue, difficulty 0-7, damage 0-3,
  ?, ?, event; then 0x0C3C6412 HIDDEN CHAR, 0x0C3C6413 RELEASE ITEM 0-5, 0x0C3C6414 GAME MODE (ARCADE / DC ORIGINAL /
  ADVENTURE), 0x0C3C6416 LEVER TYPE) and 0x0C3C59A0 + 43..53. The operator's CONFIGURATION(2) page is the game's own
  (0C053300 draws it): HIDDEN CHAR 0x0C3C65EA, HIDDEN STAGE 0x0C3C65EB (0-6), EXTRA OPTION 0x0C3C65EC.
- The debug soft switches (0x0C2FC665 + switch * 12 + item, names at 0C22301C..: hit disp, no timer, immortal, VITAL 0,
  CPU 1p-4p and more) are read only by their own menu in this build: writing them changed nothing.
- 0x0C2F9468 the HUD's health bars (four floats a row, following the fighters' health).

- Frame data and the frame meter (2026-12-27): a fighter's attack from its first frame until it can act is +0x3791 = 7
  (found by pressing each button once and over and over in a training battle: a press takes the frame it clears);
  its active frames are those its state (+0x203) is 2 or 3, which are those it is in the hit list; reeling (+0x91) is a
  hit taken. Seen over random play: the kick 10 / 4 / 35, punches 8 / 5 / 16, a knock-down +54 to the attacker.

## Next

- The rest of the board's settings on the Board page (continue, join-in, event: which byte is which not yet tried), the
  hidden stages, the item level and the game modes (DC ORIGINAL, ADVENTURE) as choices.
- The computer's two fighters out of the battle altogether (they stand still but can be hit; knocked out, the battle
  ends, since it ends when two are left).
- The dummy's answers to being hit (reeling is known now, pstone2.h kReeling; the game has no guarding).
- The power gauge and the three power stones (for a refill), the items, the stage chosen.
- Four players on a 4P lever cabinet.
- tools/explore.sh's runs, for the training session and the later stages.
- Nothing played by hand yet. Sound not listened to.
