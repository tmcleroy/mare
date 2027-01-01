# The Rumble Fish (Atomiswave, set rumblef): progress

Dimps' 2004 fighter whose characters are drawn from many separately moving parts (the program's own date: 10 March 2004),
on Sammy's Atomiswave. The first game, not The Rumble Fish 2.

## State (2026-12-23)

- The set: MAME's `rumblef`, every file's CRC and SHA-1 as MAME's `dc_atomiswave.cpp` lists them. A plain Atomiswave cart
  (0x8000000 bytes), its key worked out at load as for the other Atomiswave games; nothing in the toolkit needed
  changing.
- Boots in C++ with no BIOS code run: Dimps' and the Atomiswave logo, the opening, the attract show, the title, How To
  Play, the character select, a fighter's profile, the map, the matches, the winner's screen, the challenger's.
- Sound: the driver it uploads is translated (docs/SOUND.md section 8, `tools/check_sound.sh`), since 2026-12-27.
- Seen headless only (the software renderer); nobody has played it, listened to it, or seen it in a window or with the
  GPU renderer.

- CPU: translated (block_list: 29,108 blocks, from the attract loop, the test menu, games against the computer to the ending,
  the name entry and the game over, two-player games, and training sessions with each of the ten fighters on both sides and
  on all eight stages). Held-out random runs: 15,000 frames of two players, 20,000 against the computer and 12,000 of a
  training session with nothing interpreted, 12,000 of a session with the game playing player 2 at its hardest 146 of 4.2
  billion blocks.
- Checks (2026-12-23, the translated build): tools/check.sh 4,000 frames of a match and 3,500 of a training session the
  same, nothing interpreted; --state-test in a match and in a session the same after loading; --rollback-test 4 over
  5,000 frames of a match and 4,000 each of sessions with the dummy guarding and answering, and played by the game, the
  same hashes (recording and replaying: 649 frames, interpreted); tools/check_online.sh 5,000 frames the same on both
  sides; tools/check_dummy.py every line; a match kept and played back, 12,262 frames in step, and in step again after
  seeking and a side taken over and given back.

## Model viewer (2026-12-25)

Alternative modes, Model viewer (runtime/model.h; src/model.cpp): all ten fighters, Greed among them, on the eight stages or
a plain colour. Headless only; not seen in a window, with the GPU renderer or played with a pad.

- The animations are the motions of the character's pose data (the pose at the fighter's +0x8C: a count and 16 bytes a
  motion, the last frame at +8), one list, A0 on: 95 for Zen, 83 to 124 for the others. A bank may
  also hold what the character throws: Viren's first are a bottle, a bag, a knife, a wrench and a syringe. Found by watching the frame
  (+0x98) being stepped (0x8C03CC6C) and reading who sets the motion (0x8C03CBAE, 0x8C0160E4). A frame is shown by
  setting the motion on the pose and the frame one step short of it: the game's own stepping arrives there and poses the
  parts, turned and scaled as in a fight. The speed is that of the first move step that plays the motion.
- The match: the select cursor (32 bits a side at the game record +0x84; RAM after 0, 1 and 2 presses down) and the
  stage, written while the way to the round is pressed through.
- Player 2 is held far under the floor, on player 1's place across: the view follows the higher fighter up and both
  across, so it follows player 1 alone.
- The picture: the stage is what is not translucent or lies behind depth 0.4; a fighter's parts are 256-colour textures
  in front of it, its shadow the same parts in black. The HUD's are other formats.
- The feet in the picture: the record's place of a frame before (+0x14, +0x18), no frames behind (a jump at 3x stays put;
  with the place as it is now it swung by a hundred pixels).
- The plain colours and the exported pictures need the plain polygon unfogged (video/model_view.cpp, AddPlain's TSP
  0x20800000): as 0x20000000 this game's fog table colours it, so every plain colour is the same grey and an export is
  not transparent. Seen right with that bit set in a build of its own.
- Checked: tools/check_model_viewer.sh rumblef, all ten ok, no animation with nothing drawn; the game's own picture of the
  same place beside the viewer's in the middle and at both walls on most stages (nothing but the HUD missing).

## Facts found

All in src/rumblef.h. In short:

- **The program is a tree of small modules with accessors**: 0x8C02EB1A hands out the game's own record (0x8C3E3224), 0x8C01F2B2
  the scenes' (0x8C29E1DC), 0x8C0338BE the match's (a pointer at 0x8C0A1820), 0x8C03C692 the fighters' list (a pointer at
  0x8C0A193C). Tasks carry their names ("GM OBJ MAIN", "ROUND START"), and the developers' debug menus are still in the
  program with the stages' names in the order of the game's number for them.
- The scenes: a table of 35 at 0x8C093980, 44 bytes each. The scene now, the next, and how far the change is, logged from
  the power on through whole games.
- The match's clock: the word that went down one a frame while the picture's clock went from 48 to 40. From it the
  match's record (the pointer to it), then the routine of each frame (0x8C033B82, 0x8C033E00, 0x8C0340D6), which named the rest:
  its state bits, the view, the fighters' list, the round's winner.
- A fighter: its place, health, state, the other fighter, its work. Each word was logged every frame over a light and a strong
  punch and kick, a dodge, the same guarded standing and crouching, and jumps.
- **A move's step** (0x118 bytes, a table of a few hundred for each character): its kind (the same numbers for every
  character), how the fighter stands, how the attack has to be guarded and how strong it is. Known from the attack's
  first frame, so the dummy guards high and low from there. The game's computer player reads the same word to choose its guard
  (0x8C041238).
- What a fighter still reels for is a float (+0x104), 0 on the last frame it is held; getting up ends with its animation.
- The gauges: a poke of each word and the picture. Offense and Defense stop at 256 (0x8C03586A), the guard at 300;
  Critical is both full. The guard gauge at 0 is a crush, the balance under 0 a stun of so many frames, three more gone on
  each frame something is pressed (0x8C03F1F2).
- The computer player: a state bit of the fighter says who works it, asked each frame (0x8C033C4E). 0x8C040C30 makes its work
  as a round begins; the dummy's "Played by the game" does the same writes when the row changes in the middle of one.
  Its level: a byte, from a table by the test menu's level and the match one is at (the first match of the board's own
  setting is the easiest there is, and so is "as the game has it" here).
- Greed: the select screen's last character (0x8C3E5404, 8) at 9, as the test menu's password makes it.
- The rounds won and the rounds a match takes, from the routine that ends a KO's scene (0x8C02EF94).
- The board's game settings while it runs: from 0x8C3E33F4, level, the clock against the game and between two players, the
  rounds against the game and between two players, the music's and the effects' volume (0x8C032478 copies them from the
  saved ones at 0x8C3E35FC).

## How each feature was seen (headless)

| Feature | How it was seen |
| --- | --- |
| Free play | the credits read at each Start: one player beaten and continuing, 8 Starts in 30,000 frames; two players, matches and new challengers, 10 Starts in 40,000 and 4 in 30,000: 3 before each, 2 after, 3 again within forty frames. Off, with two coins: two Starts, then none until the next coin |
| Straight to the title | the title from frame 59, where the first logo came up at 58 and the second ended at 558; nothing of the logos left over it |
| Two players | player 2 joins on How To Play as a challenger; both choose; matches, the winner's screen, the loser's continue or a new challenger; the match's result once a match, for the side that won it |
| Training session | from Start to the fight with one button pressed again and again: both fighters, the select screen's clock standing; every stage of the Stage row in a picture |
| Start over | all six places (middle, both corners, sides swapped) in pictures |
| Health, clock, gauges | the bars full again a second and a half after the last hit, the clock at its full length, Critical on both sides with both gauges held; the same from a save state of another match with the clock run down and player 2 hurt |
| Combo readout | a standing light punch 11, a strong one 48, a throw 58 against Aran (400 a full bar) |
| The dummy | tools/check_dummy.py: every line; guards: Zen's four buttons standing, crouching and jumping, all guarded, each standing or crouching as it needs; a fireball guarded |
| Answers | a button's and a recording's attack out on the frame after player 2 is free (from a hit, a guarded one and a sweep's knock-down), the soonest a player pressing every frame gets one: the frame before is told by what is left of its reeling, or the end of getting up |
| Input display | read in the log: a quarter circle and a punch by player 1, dodge and kicks by player 2, each with its frames |
| Stun | 210 frames alone, 32 with the dummy mashing |
| Played by the game | player 2's side takes over on the frame the row says so and gives back when it says otherwise, at level 1 and at 8 |
| Greed | after Aran on the select screen, for both players; a match of two |
| Throw escapes | Zen's throw of a standing Aran got out of before its first hit (a throw of its own, pressed from two frames after the catch) |
| Hit boxes | on the heads and bodies (turned with them), the attacks, Zen's fireball and the bodies that push, over the picture they belong to, standing, attacking and jumping |
| Frame data | Zen's standing strong punch: startup 6, active 4, recovery 21, -7 on hit |
| Board page | 90 seconds and one round in a session; English on How To Play |
| Widescreen | the Wharf 16:9 through a round's introduction, FIGHT, hits, a KO, 1P WIN and PERFECT, the winner's screen 4:3; both ends and the middle of all eight stages: the picture stops where the stage does, the skies of the Uptown and the Ruins (no wider than the board's picture) stretched across it, the Tunnel's back wall and pipes drawn out to its right edge. In a hidden window on the GPU renderer, with the hit boxes and every readout on: the same again. The frame hashes the same with it on and off over 5,000 frames |
| Frame wait | passed over (SH4::SetIdleLoop) or run through, the same 3,000 frames: 102 frames a second against 83 on one core of an M4 busy with other work |
| Rollback | --rollback-test 4 the same hashes as a plain run: a match, and training sessions with the dummy guarding, answering, replaying and played by the game |

## Not there yet

- Getting up and recovering: nothing found. Every button and direction, some in pairs, pressed through a throw's and a
  sweep's knock-down changed nothing; after other moves not tried.
- Counter hits, and what the game lets a guarding fighter do with its gauges: not looked at.
- In widescreen the hit boxes are cut off at the edges of the board's part of the picture, where the shared drawing ends (every
  game's, docs/VIDEO.md): with the fighters at a stage's end, the half of them past it has none.
- Frame data not compared with published tables.
- In widescreen the Tunnel's own dark hollow behind its left columns shows as black at the picture's upper left with the
  fighters at the right end: the stage has nothing drawn there. The last stage shows a few black columns between
  its pillars at the far edge, the same way.
- In widescreen the bars and the clock stay where the board has them, only the gauges at the foot go to the corners (the frame
  round the bars and the clock is drawn in one: docs/VIDEO.md); the attract show's matches are 4:3.
- A training session's save state does not keep how long ago each side was hit (Health refills' wait of a moment is
  counted outside the board).
