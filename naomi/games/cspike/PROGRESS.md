# Cannon Spike / Gun Spike (NAOMI, M2 cartridge, set cspike): progress

Psikyo and Capcom's 2000 arena shooter for one or two players together. Started 2026-12-24. Everything below was seen
headless; nobody has played it by hand, listened to it or seen it in a window.

## State (2026-12-24)

- The set is MAME's `cspike` (841-0012: epr-23210 and twelve 8 MB mask ROMs from 0x800000). The program's header says GUN
  SPIKE for Japan and CANNON SPIKE elsewhere; the board boots it as USA (2000 / 05 / 11).
- The 315-5881's key is never stored. The game deciphers one stream, at frame 42 (subkey AF56, the board's RAM filled
  from 0x8A180 in the ROMs), as a check against the table just before it in the ROMs (0x89F7C): that table is the plain
  text the key is searched for with (`m2_samples`). With a wrong key the game stays at Now Loading Game.
- Boots in C++ (no BIOS): Now Loading Game, the date, the warning (to about frame 1100), the logos, the story, the
  characters, the title (3000 to 3200 with no coin; at once with one), two demos. A game: the player select, the mission's
  name, ten missions with their bosses. A second player joins at any time.
- Picture: level 1 at the board (`video_source = board`), 640 x 480. The models are drawn by Sega's NL library.
- Sound: the C++ driver runs it. The exclusive tone kinds it handed to the ARM are written since 2026-12-29
  (docs/SOUND.md section 6). Beside the ARM, piece by piece: 0 of 1,201,081 differ in 4,000 frames of attract mode, 0 of
  2,057,981 in 5,100 of play, none left to the ARM. The sound the same with rollback, Run-ahead, Draw at once and Rewind.
  Not listened to.
- Buttons, seen one by one in mission 1 and in pairs: 1 shoots, 2 attacks, 3 marks (the sight follows an enemy) and 4
  marks too; 1 and 2 together are the heavy shot; 1, 2 and 3 together the special (one of the stock).
- There are no lives: a health bar, then the continue screen.

| Feature | How it was seen |
| --- | --- |
| Free play | the credits at 9 from none; Start takes the player select and a game |
| Special on one button | button 4 brings the special and takes one from the stock; off, it marks as on the board |
| Start at mission 2 to 10 | each seen beginning with its own number, arena and enemies |
| Infinite health | both players' bars full over random play in every mission, a lengthened bar (11) too |
| Infinite specials | the stock back at 2 after each |
| Widescreen | missions 1, 2, 4, 5, 7, 9 and 10: the arenas go on to the wide picture's edges, nothing missing there |
| Input display | the features' run, no picture kept |
| Hidden characters | Bulleta (B.B.Hood) and Rockman (Megaman) chosen and played, by either player; Cammy's blue outfit by up or down |
| Hit boxes | over the players, enemies, a bullet, shots, a boss and its beam, in missions 1, 5 and 10; the camera moving |

## Facts found (src/cspike.h)

- The credits: 0x0CBB22F8. Dumps at 0, 1, 2 and 3 coins gave sixteen words; 7 put into each, only this one was shown.
- The HUD's block for each player, 0x0CACB854 + 0x94 a player: +0x10 the character's place in the select, +0x18 the
  player's object, +0x20 the health bar as drawn (it follows the health), +0x40 the specials: the count itself (0 put there: no
  special comes out; 5: five to use). Written by the script's message routine at 0x0C02C3D4.
- The player's object, from a pool of 0x280-byte records, another from scene to scene: +0xC4 health and +0xC8 a full
  bar's, floats, 10 as a game begins. A pickup makes the bar longer (11 seen).
- Damage: 0x0C02F170 on (health less the attack's power times the difficulty's factor), 0 at the least.
- The mission: 0x0C9F8000, 0 to 9. A new game puts 0 there from 0x0C03936A; the demos set theirs at 0x0C0386D6.
- The hidden characters: bits 0 (Bulleta), 1 (Rockman) and 2 (Cammy 2) of the 16-bit 0x0CAECCF0, in the settings kept in the
  EEPROM, set by the test menu's maintenance code. 0x0C037C30 on works out how many the select goes through (0x0CAEB058)
  from them, or from the days counted at 0x0CAECD10. The feature leaves the word alone: it writes the count as the select
  begins and answers yes at 0x0C045126 (Cammy's outfit).
- The hit areas are spheres (cspike.h, kAreas): three groups (the players and their shots, the enemies, the rest) by three
  channels (what hits, what is hit, bodies). The tests, 0x0C02E96C on, are each group's hits against the others' hurts: two
  spheres no further apart than their radii (0x0C02E9EE).
- The camera: the view at 0x0CBACAA0, the scale 738.6 (36 degrees up and down) at 0x0CBACD7C. A step's areas are its own
  picture's one render on (runtime/shown_boxes.h).
- The game's logic is a script engine with its own bytecode; its keywords' names are in the program (0x0C094300 on:
  SetHitArea, AddHitArea, SetPlayerStatus, ...), as are the characters' (0x0C0989F0: Shiba, Nash, Arthur, Cammy, Simone,
  Bulleta, Rockman, Cammy 2) and the difficulties'.

## Checks (2026-12-24)

- Interpreter against translated code (tools/check.sh): 3,000 frames the same, into mission 1, 1 block interpreted.
- Translated: 16,845 blocks: the attract, the ten missions with their bosses, the ending, the second loop's start and
  the test mode's RAM test. A run explore had not done (mission 5, 3,000 frames): 385 of 1.0 billion interpreted.
- `--state-test 3450:3650` in mission 7: the same after loading. `--rollback-test 4` over 300 frames of mission 2: every
  hash a plain run's.
- Online, two copies with late and lost packets, both players in mission 1: 2,996 frames the same, 73 rollbacks.
- Widescreen on and off: 201 frames of mission 6 with the same hashes.
- Input lag: shot held from frame 2150: the board's state differs from 2151, the picture from 2153.
- Hit boxes and hidden characters (2026-12-24): off, 300 frames of mission 2 hash as before them; the boxes on, the same
  hashes; the characters on, one byte differs (the select's count), rollback as a plain run, and online with B.B.Hood
  chosen on one side the two copies stay the same.
- Side art: made from the power on, the title.

## Finding things

- Start = 0x8000, shot = 0x0200, attack = 0x0100, marking = 0x0080 (`--press FRAME:COUNT:BITS`). The recipe in
  tools/explore.sh: free play, Start at 1500, shot at 1700; mission 1 from about 2100.
- Each run from the power on waits for the key's search (some 45 CPU-seconds). `--save-state` once after frame 42 and
  `--load-state` from then on leave it out.

## Next

1. Someone playing it by hand: the controls, the sound by ear, the speed against a board.
2. The board's settings (difficulty, vitality), a custom soundtrack, straight to the title.
3. The HUD out to the wide picture's edges.
