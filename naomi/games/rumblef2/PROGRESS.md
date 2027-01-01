# The Rumble Fish 2 (Atomiswave, set rumblef2): progress

Dimps' 2005 fighter on Sammy's Atomiswave, the second of the two. Its program grew out of the first game's (games/rumblef),
and much of what is known here was found by lining the two up.

## State (2026-12-25)

- The set: MAME's `rumblef2`, every file's CRC and SHA-1 as MAME's `dc_atomiswave.cpp` lists them. An Atomiswave cart of
  0xE000000 bytes in banks (as The King of Fighters XI's), its key worked out at load; nothing in the toolkit needed changing.
- Boots in C++ with no BIOS code run: the logos, the opening, the attract show, the title, How To Play, the character select,
  the match against the computer and between two players.
- Sound: the driver it uploads is translated (docs/SOUND.md section 8, `tools/check_sound.sh`), since 2026-12-27.
- Seen headless only (the software renderer); nobody has played it, listened to it, or seen it in a window or with the
  GPU renderer.

- CPU: translated (block_list: 31,377 blocks, from the attract loop, the test menu, games against the computer through all eight
  matches to the ending, the whole of the credits, the name entry and the game over, two-player games, and training sessions).
  Held-out random runs: 22,000 frames each of training, the computer and two players with at most 754 of 7.8 billion blocks
  interpreted; four whole games of 45,000 frames with at most 1,126 of 15.5 billion.
- Checks (2026-12-25, the translated build): tools/check.sh the same over 800 frames of a match, 700 of a training session, 3,500
  from the last match through the ending to the game over, and 7,300 of the ending and credits left alone; --rollback-test 4 over
  1,200 frames of a match and 700 of a training session with the dummy guarding and answering, the same hashes as a plain run;
  tools/check_online.sh 2,400 frames the same on both sides (167 rollbacks); --state-test in a match the same after loading, in a
  session too with Health refills at once (see below); tools/check_dummy.py every line; every stage of the Stage row in a picture.

## Model viewer (2026-12-25)

All sixteen characters (Greed, Hazama and Beatrice with their bits set on the game's record) and the nine stages. The
animations are the motions of the character's pose bank; what it throws or drops is among them. The first game's
`model.cpp` with the pose moved: found by lining up the records, then watching what writes the fighter's frame (+0xB4).

- The pose is at the fighter's +0xAC; 0x8C020264 sets its motion, 0x8C04B520 and 0x8C04B5C4 set and step the frame.
- The select's cursor: writing the character at +0x58 of its work and pressing LP chooses it (tried).
- Player 2 is held 20,000 under the floor. At 3,000 the game still drew its shadow, grown, on the stage behind.
- The health and gauge bars are untextured polygons of the opaque list, in front of depth 0.4; hidden by that.
- Checked: each stage in the viewer beside the game's own picture of the same place (middle and both walls, not every
  one of each): nothing but the HUD missing. The check script: all sixteen ok (Typhon's A142 draws nothing in all of
  its 38 frames; not compared with the game playing it).
- The plain colours and the exported pictures need the plain polygon unfogged (video/model_view.cpp, AddPlain's TSP
  0x20800000), as in the first game: without it an export is opaque. Seen transparent with that bit set in a build of its
  own.

## Facts found

All in src/rumblef2.h. In short:

- **The program is a tree of small modules with accessors**, as the first game's: 0x8C037DA2 hands out the game's own record
  (0x8C3A5950), 0x8C032A10 the scenes' (0x8C390F4C), 0x8C04AAEA the fighters' list (a pointer at 0x8C0B3108). RAM of both games
  in the same scene, and the same routine in both programs, gave most of the rest.
- The scenes: a table of 33 at 0x8C0A4528, 48 bytes each; the scene now, the next, and how far the change is, logged from the
  power on through a match.
- A game against the computer: eight matches, the last against Beatrice, then scenes 24 and 25 (the character's ending), 26 (the
  credits, passed by a button), 28 (the name entry) and 29 (the game over). A deciding round out of time with both healths the same
  is counted for both sides, and the game against the computer is lost.
- The stages: nine (0 to 8), each seen in a picture; a number past them does not load. The names on the Stage row are ours,
  from what is in the picture and the first game's names; no list of names was found in the program.
- Characters: sixteen (0 to 15), and the select screen's grid (0x8C0AA5D0), which has a place for Greed and Hazama and none
  for Beatrice: the "?" gives her now and then once she is open (3 times in 36).
- The hidden characters: a word of bits a player (0x8C3A5CB4, from +0x364 of the game's record); either side's opens them for both.
- A fighter has the first game's words, each some bytes further on. A move's step is 0x118 bytes as there; its kinds have three more
  numbers before the reeling. The two were read off a log of every frame over the four attacks, the dodge, jumps, dashes,
  a throw and guarded hits.
- **What an attack needs to be guarded** (+0x20 of its step) and how strong it is (+0x22) are known from its first frame.
- What a fighter still reels for is a whole number here (+0x138; a float in the first game), and the freeze as a hit lands is at +0x16C.
- **Which way a fighter faces and who works it are other bits than the first game's**: 0x04000000 it looks right, 0x08000000 the
  computer's (0x8C03E5E4 asks it each frame). Caught by a throw is 0x8000, until the throw's first hit.
- The computer player: 52 bytes a side at 0x8C3A93A4. Its scripts are read from the cartridge for every fighter as the match is
  made, a player's too (0x8C0506C0), so either side can be handed over at any moment; 0x8C0507DC makes it ready as a round
  begins, and the dummy's "Played by the game" does the same writes.
- The gauges, by a poke of each word and the picture: Offense +0x30 and Defense +0x34 of a fighter's own work, 256 a part and
  three parts; both full are Critical. The guard is +0x18 (300), the balance +0x1C (256); emptied, the fighter is stunned (+0x5E:
  240 frames, one less a frame).

- **The boxes** (0x8C04C08C counts a thing's, 0x8C04C0B4 works one out): not the first game's way. What a fighter was last drawn
  from keeps its boxes, already worked out in the picture's pixels; the hit test (0x8C041730, 0x8C041950) takes them back to the
  stage. Kinds from 18 on are the attacks'. A thing whose state has 0x40000000 or 2 is not tested (a dash's after-images).
- **The view draws near by the places alone**: with the fighters close every place in the stage is multiplied by 1.12 (the match's
  +0x68) before it is drawn, the pictures staying their size, and the boxes are tested without that. So drawn as they are
  tested they stood up to 38 pixels off their fighters; each thing's boxes are moved over with its own picture.

## How each feature was seen (headless)

| Feature | How it was seen |
| --- | --- |
| Free play | three credits kept, a Start takes one |
| Straight to the title | the title from frame 61, where it came up after 561 |
| Hidden characters | their two places on the character select open with it on, shut with it off; Hazama chosen is character 11 in the match; a match against Greed; Beatrice from the "?" |
| Training session | from Start to the fight with one button pressed again and again, the select screen's clock standing; the Laboratory from the Stage row |
| Gauges | Critical on both sides with both held |
| Clock, health | the clock at its full length, health at 400 |
| The dummy guards | a strong punch and a light punch, both guarded with no health lost; the same two with it off took 46 and 8 |
| Hit boxes | on the head and body standing, crouching, jumping and thrown about, near and far, both ways round; a jumping kick, a low punch, something thrown; the picture they belong to (one behind, as the first game) found on a jump |
| Frame data | a random fight's moves: a light kick crouching 5, 4, 11 and +3 on a hit; 1,199 frames' hashes the same with all of it on and off; --rollback-test 4 and --state-test pass with it on |
| Throw escapes | a throw (towards and strong punch, close) on a standing Aran: 33 off his health with it off, none with it on. A throw of his own gets him out when pressed within some four frames of the catch, not later |
| Played by the game | from a session's middle at levels 1 and 8 (walks up, combos of 17 hits, its gauges spent) and given back 300 frames on: it stands again |
| Widescreen | all nine stages at the middle and both ends; a round's introduction, FIGHT, hits, K.O. and its flashes, YOU LOSE; 799 frames' hashes the same with it on and off. Software renderer only |
| A whole game | eight matches, the last fight, the ending, the credits, the name entry and the game over, in pictures |
| Board page | level 8 and two rounds, read in the game's own copy |

## Not there yet

- A training session's save state does not keep how long ago each side was hit (Health refills' wait of a moment is counted
  outside the board), as in the first game.
- The sound reaches the 16-bit limit: 8% of the samples of twenty seconds of a match, 1.4% of the attract show's (the first game's
  2.1%), the same on both sides. The board is set to mono, and its master volume and mono are applied as Sega's manual says
  (third_party/caique_aica_model.h). The King of Fighters XI and Samurai Shodown VI never reach it. Not compared with a board's own output.
- In widescreen: the bars and the clock stay where the board has them (the frame round them is drawn in one), as in the first
  game; the Factory's floor ends in the dark at the far left; the Foundry's back wall is drawn wider at the left, with a
  hairline between two of its pieces; the Laboratory's is drawn wider at the right.
- Beatrice's own number as the computer's (0x8C050984 writes one of her strengths as a match begins) is not set when the
  dummy is given to the computer.
