# Dead or Alive 2 Millennium (NAOMI M2 cartridge, set doa2m): progress

Tecmo's 3D fighter, the Millennium update of Dead or Alive 2 (2000). One-on-one fights, Story, Time Attack, Survival
and Tag Battle, the danger zones. The third game on the M2 cartridge, after Project Justice and Power Stone 2.

## The set

MAME's `doa2m` (naomi.cpp): `doa2verm.ic22` and the 21 mask ROMs `mpr-22100.ic1` to `mpr-22120.ic21s`, 0xB000000 in
all, and the cartridge's serial flash `841-0003.sf` (an X76F100, `board_id`). The CRCs in game.cfg are MAME's. The
315-5881 key is worked out from the set as the game starts (runtime/m2cart.cpp's search) and never stored.

## State (2026-12-22)

- Boots in C++: the I/O board's test count, Tecmo's logo, the title (about frame 3400; 1450 with straight to the title),
  the attract fights, the mode select (Story, Time Attack, Survival, Tag Battle; ten seconds, then Story by itself),
  the character select (fifteen seconds) and Story's first fight. Player 2's Start at the character select joins it
  (versus: Kasumi against Ayane, a 40-second round, its own stage). Seen headless only; nobody has played it by hand.
- The cipher: the boot program (0x0DE00000, from ROM 0x1C6900) deciphers the main program straight from the ROM, a
  128 KB stream a frame, through the 315-5881. Those streams' counter starts at the word's address in the ROM, not at 0
  as for streams read from board RAM: game.cfg's `m2_samples` take a `:rom` suffix for that (runtime/romset.cpp).
- CPU: translated. games/doa2m/block_list: 43,523 blocks: the first 23,632 from a 6,000-frame run to the first fight
  and the code read as the game's own loader leaves it in RAM (port/headless.cpp's block code: the board run for its
  first 20 seconds, as the main program is not in the ROM as it runs), then two explore rounds (2026-12-22, on the Air:
  seeds 1-4 of training, arcade, versus and tag battle (tools/explore.sh's "tag" kind), the attract, the recipe and the
  test menu, 19,409 new blocks; seeds 5-7, 487 more). Held-out 15,000-frame runs (seed 77), blocks interpreted before
  and after: training 4,705,006 to 3,482; Story 2,365,809 to 228; versus 3,614,205 to 1,344; tag battle 4,874,555 to
  1,555 (of some 5.3 billion run). Translated
  with drawing about 80 fps headless on the Steam Machine, 124 fps without drawing.
- Picture: level 1 at the board (`video_source = board`). Modifier volumes (the shadows) are drawn.
- Sound: the driver it uploads is translated (docs/SOUND.md section 8, `tools/check_sound.sh`), since 2026-12-27.
  Not listened to.

## Features

| Feature | State |
| --- | --- |
| Free play | works: the credits kept at 9 (the title shows CREDIT(S) 9) |
| Straight to the title | works: the I/O board's test count ended (title at about 1450 in place of 3400) |
| Two players, versus | works: player 2's Start at the character select or in a fight (the game's own) |
| Save states | checked: --state-test in a fight, translated and interpreted |
| Rollback, online | checked: --rollback-test 4 and 8 the plain run's hashes (story and versus, 4,400 and 4,800 frames); tools/check_online.sh 5,000 frames the same on both sides (429 rollbacks). A training session: see the checks |
| Training session | works: Start takes the board to the character select with both in, both choose, the fight |
| Health refills, infinite time, clock runs | works: refilled to what the round began with (300 in a training session's one-on-one fight, 240 in a tag battle, as the life settings have it); the clock's seconds held at 99, in tag battle too |
| Input display | works; the side a fighter faces is not read yet (player 1 taken as on the left) |
| Combo readout | works: a combo is the hits while the one hit stays in its being-hit state (0x0C25311C) |
| Dummy: stands, crouches, jumps, record, replay, Coin keys | checked: tools/check_dummy.py doa2m, every line ok |
| Dummy: played by the game | works, from the session's Start: player 2 is never joined (the session is told it is in), so the fight is the game's own one-player fight against the computer, at the board's CPU difficulty (Helena attacked; player 1's health down to 221 in 900 frames). Chosen in a fight, it takes effect at the next Start: every byte tried mid-fight (0x0C24309E, 0x0C24328E, players in) left player 2 standing |
| Dummy: guards, answers after a hit | works: holds Free (the game's guard) while an attack of player 1's is coming; a punch walked in 8 times: guard off, 88 frames in the being-hit state; on, 88 frames guarding (state 7), no damage. Answers: the button chosen, the frame it is free after a hit or a guard (with Light punch: moves of its own seen). High, mid and low of an attack are not known: it guards standing (Crouching: down with Free) |
| Dummy: throw techs, getting up | not done |
| Board page | works: CPU difficulty, Story life, versus rounds, versus life, versus round time, written over the game's own as it runs (the board's save untouched). Checked in versus: 30 s and Smallest give a 30-second clock and 200 health (Normal: 240), No limit 255 and 65,535 |
| Cheats | none yet: the test menu has no unlock, and none found in RAM |
| Tag battle in training | works: the Training page's Tag battle takes a session's Start to Tag Battle (the mode select's cursor held on it), each side chooses two, Free+Punch+Kick tags. The fight's step is 9 (2 one-on-one); the first two fighter records are the two in (the 0x68-stride table at 0x0C257BEC keeps all four), so the clock, refills and the dummy work on whoever is in |
| Widescreen | not done |
| Hit boxes | works, in all four modes: the parts of each fighter that can be hit (balls, and capsules along the arms, legs and body) and an attack's balls on the frames it can hit. Seen lined up over standing, punches, kicks, jumps, throws, juggles and turned cameras (1,200 frames of random play, headless); a fighter on the ground has none, as the game tests none. Not seen: another pair than Kasumi and Ayane, a tag battle |
| Frame data, frame meter | works, from the move's part (0x0C25311E) and the states hit and guarding (0x0C25311C); not compared with a published table |
| Side art, cover | game.cfg names them (the title at 3500 from the power on; libretro's box art) |

## The facts (src/doa2m.h), and how each was found

- Credits, 0x0C3224FC: RAM compared over 0, 1, 2 and 1 credits; 7 written there shows "CREDIT(S) 7" on the title.
- The I/O board's test, 0x0C2CD0AC: a count of frames down from 1935 (1435, 935, 435 at frames 1000, 1500, 2000; its
  seconds at 0x0C2CCF80). 1 written while it is above 1 ends it.
- The step, 0x0C24252A (0 attract, 1 the choices, then the mode's own for its fights, alone or with two players: 2 Story, 3 Time
  Attack, 5 Survival, 9 Tag Battle; 2 and 9 alone were known until 2026-12-28, so nothing read from a fight worked in the
  other two. A two-player match ends the same way in all: the board's match point, one round in a tag battle); the choice screen, 0x0C25357B (1 the mode select, 2 the
  character select); the round's part, 0x0C253128 (0 intro, 1 fought, 2 KO, 3 and 4 the replay), from a per-frame log
  of the region: 1 at 6092, 2 at the KO (7796), 0 again and 1 for round 2 (8481). A punch held from 6090 comes out by
  6105: controls are live while it is 1.
- The clock: seconds at 0x0C2560F9 (99 written there holds the display), its frames at 0x0C2560FA.
- The fighters: 0x68-byte records from 0x0C2544F0; health 16 bits at +0x24 (300 full: written, the bar stays full; the 16 bits after it hold a hit's damage for one frame, 18 for a punch, until the game takes it off), the
  last hit's damage at +0x2A, the place as floats at +0x08 (across), +0x0C (up), +0x10 (along).
- Players in, 0x0C242608 and 0x0C24260C (32 bits, 1 in): set at player 1's Start and player 2's join.
- Chosen, 0x0C242FCD (player 1) and 0x0C24301D (player 2): 0 to 1 at each player's button in the character select,
  with player 2 in before and after player 1 chose (RAM compared before and after each press).
- The computer plays player 2, 0x0C24309E (16 bits): 1 in a one-player game, 0 from player 2's join.
- Characters, 0x0C243240 (player 1) and 0x0C24324C (player 2), 32 bits: Kasumi 11, Ayane 13.
- Buttons: Free 0x0200, Punch 0x0100, Kick 0x0080 (the JVS bits); Start 0x8000.
- What each fighter is doing, 0x0C25311C (player 1) and 0x0C25311D: 0 free, 3 in a move, 7 guarding a hit, 9 being hit
  (from a per-frame log of 0x0C252E00 over a punch walked in: 3 from the press, 9 on the one hit for 12 frames; the
  bytes swap over when player 2 attacks). The move's part, 0x0C25311E and 0x0C25311F: 1 active, 2 recovery, 0 else.
- What is tested for a hit: found back from a landed punch. The step's 0x0C060390 takes a hit when the attacker's record
  has +0x3E set; 0x0C082BE0 clears that each step and 0x0C082C40 sets it: up to 15 balls of the attacker (places, radii and
  kinds in tables by side) against up to 16 parts of the other, balls (0x0C082F24) or capsules (0x0C082F98), touching when
  nearer than the two radii together. Run only while the attacker's move is at its active part and has touched nothing
  yet. src/doa2m.h has the tables.
- The camera: the view at 0x0C253228, the picture's scale at 0x0C3123DC (749.83 pixels). The boxes belong to the picture
  one step on (ShownBoxes 1: a punch's balls lie on the arm in the very picture it is out in).
- The mode select's cursor, 0x0C2430CC and 0x0C2430CD (the same): 0 Story, 1 Time Attack, 2 Survival, 3 Tag Battle;
  3 written as its count runs gives Tag Battle. The tag fight's step (0x0C24252A) is 9.
- The settings (test mode, GAME OPTION's STORY MODE and VERSUS MODE pages, each choice stepped and RAM compared):
  CPU difficulty 0x0C2563FA, Story life 0x0C257AD4, VS match point 0x0C256E7D, VS life gauge 0x0C256E75, VS set time
  0x0C256404, each the choice's index.

## The checks (2026-12-22, on the Steam Machine's Linux build)

- tools/check.sh: the recipe's 3,000 frames from the power on the same (136,783 blocks interpreted, the boot program's
  own and the loader's); a training session's 4,600 frames the same (8,185 interpreted).
- --state-test 4200:4500 in a training fight: the same after loading, translated; 4300:4400 interpreted the same.
- --rollback-test 4 over 4,400 frames of a training session: differed from frame 3,723 (in the character select).
  Found (2026-12-23): not the board's (the 3 bytes NAOMICOMP_ROLLBACK_CHECK showed are in its event list, a frame's
  timing that follows) but the session's: player 1's controls choosing for player 2 and what they held were left out
  of rollback's states (runtime/session.cpp's RollbackState now keeps them), so a frame run again kept Free from player 2
  longer and the choice came a frame apart. Next, from 4,143 in the fight, the features' own state: Carried and the
  dummy put back only a frame run once more, not four (runtime/dummy.h's FrameRing: the last 16 frames). Translated and
  interpreted alike; the newly translated build's --rollback-test 1 over 3,000 frames never differed.
- tools/check_dummy.py doa2m: every line ok.

## Next (round 2's leftovers)

The being-hit and guard states (the dummy's guards and answers, the combo readout's ends), the facing (input display,
the dummy's sides), the difficulty, the board settings page from the test menu, the stage (versus has its own), then tag
battle with the dummy, widescreen. An explore round and a held-out run.
