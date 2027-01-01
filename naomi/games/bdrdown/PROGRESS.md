# Border Down (NAOMI, GD-ROM, set bdrdown: Rev. A, GDL-0023A): progress

G.Rev's 2003 side-scrolling shooter: three borders (green, yellow, red) of each stage, one down at each miss. Everything
below was seen headless or in a hidden window; nobody has played it by hand or listened to it.

## State (2026-12-25)

- Boots in C++ (no BIOS) through NOW LOADING, the Japan-only warning (600 frames), the G.rev logo, the story, the title
  (about frames 4700 to 5500) and the attract demo; coins or free play; the start screen (ten seconds for the other
  player to join; shot ends the wait), the introduction, the border select and the stages (all
  six played with random controls); misses, the continue screen and the failed mission's. The ending was not reached.
- The board's DIMM, the GD-ROM and its PIC key (317-5097-jpn) as Ikaruga's and Under Defeat's: nothing new in the machine.
- Picture: level 1 at the board (`video_source = board`; no routine hooks), 640 x 480, not turned (MAME's ROT0 too). A
  stage's opening goes from wire frame through false colours (green, magenta) to the picture: the game's own effect, a
  smooth change over some 60 frames, not a fault.
- Sound: the driver it uploads is translated (docs/SOUND.md section 8, `tools/check_sound.sh`), since 2026-12-27.
  Not listened to.
- Buttons, seen in stage 1 one by one: button 1 shoots (held: straight ahead; tapped: homing shots), 2 the laser, 3 the
  ship's speed (three steps). 4 to 6 do nothing.
- Two players take turns (PLAYER 1, PLAYER 2 screens), never both at once.
- Features:
  - Free play: credits at 0x0C1B2180 (32 bits), kept at 9 when under 2. With credits, the game goes from the warning
    straight to its start screen, not through the logo and the story.
  - Straight to the title (on in the enhanced preset): the warning's task (0x8C09C764) keeps the frames left in r14; a
    native call at the top of its loop (0x8C09C78E) leaves it one, so the warning lasts a frame. With free play the
    start screen comes at about frame 490 instead of 1090.
- **Training page** (session::kPage), all of it native calls or words in the board's memory (src/bdrdown.h):
  - Start at stage 1 to 6: put into the stage word as a game begins (0x8C09B79C, just after the board clears it).
    Stages 2, 3, 4, 5 and 6 seen beginning with their own music.
  - Start on border: the game's border select offers yellow and red only once a score quota is met, so not at a game's
    start; the choice is put in as that screen is left (0x8C0814D0 for stage 1, 0x8C12D49C for the rest). Yellow and
    red seen in stage 1, yellow in stage 3. Stage 6 has no border select and is left as it is.
  - Straight to the boss: a game's first stage run on unseen (Game::runOn), the ship unhittable, until a boss's music
    starts. Stage 1's comes at frame 7,769, some 6,100 after the stage begins.
  - Stay on the border: a miss is kept with the border the stage was played on (0x8C09B984), and a ship lost on red is
    taken as lost on yellow (0x8C09B142), or the game would go to its continue screen. The BORDER DOWN screen is still
    shown, as going down one. Five misses in a row on red seen, the game going on.
  - Laser always full: the meter (a float, 100 a level) held at 599, five levels lit.
  - Can't be hit: the program has its own switch (0x0C154870, 1 as loaded), read before the ship is tested against
    things and against the walls. Off for the ship only in a player's game, never in the attract's demo.
  - Hit boxes (Ship and bullets, or Everything): the game tests circles, already on the board's picture, from one list.
    Each kind has its own color or is hidden (runtime/box_rows.h); enemy bullets and lasers are told from enemies by a bit.
    Shown with the picture they belong to (ShownBoxes); seen on the ship, bullets, enemies, shots and both lasers. The
    walls are tested another way and are not shown.
  - Score readout, two lines at the top left: BREAK (the break laser's hits in the last break) and ALL (in the stage), each
    worth 5,000 at the stage's end; at a boss, TIME (what its clock is worth now: 3,000,000 at 0 seconds left, 60,000 less
    for each second left, nothing from 50 on, 300,000 less for each second over); STAGE (the stage's score with both
    counted, as the result screen will add them) against the border's quota; RANK (16 bits: from the difficulty and the
    border, climbing with time). The words and the sums are in src/bdrdown.h.
  - Input display: S shot, L laser, V speed.
- **Board page**: Difficulty (easy, normal, hard, mania: the only setting in the game's test menu), put in as a game
  begins (0x0C1C7250); the board's own memory is not changed.
- **Custom soundtrack**: 27 songs, CRI ADX streams from the disc as Under Defeat's (the same library, its routines matched
  by their bytes). The music is on two streams (voices 56 to 59); the ship's engines (TAKEOFF, DASH1, DASH2) are on a
  third and are always the board's.
- **Attract mode**: the credits emptied, as in the other games. Seen from the middle of stage 1 (`--attract-at`): the story
  with INSERT COIN(S), then the title.
- **Practice point**: set by itself at stage 1's boss with Straight to the boss, and back to it (`--point-back`) after a miss:
  the boss's clock at 70.00, the border, the breaks and the score as they were.
- **Input lag**: 5 frames from a press (the stick, moving the ship) to the picture, five tries agreeing, as Ikaruga and
  Under Defeat.
- **Score saving**: a score of 5,000,000 (poked) and a game over with the name entry, then the program started again with
  the same saves folder: the entry is in the game's ranking (0x0C1C7E40 on) beside its own. The board's SRAM (sram.bin)
  keeps it, and the credits. The ranking's own screen was not seen in the attract's first 13,500 frames.
- Translated: 32,938 blocks, from the boot, the attract, a game with coins and random play, and tools/explore.sh
  (recipe `bdrdown`: each of the six stages on each border, 18,000 frames each, half of them with a ship nothing can hit, the attract, the test menu).
- Side art: the title (frame 5100, the copyright and INSERT COIN(S) lines cut off).

## Checks

- Interpreter against translated code, every frame's state the same: 3,400 frames of stage 1, and 3,400 of stage 2 on red
  with every training feature and the Board page on, random play (none and 3,009 blocks interpreted).
- Runs explore had not done (stages 4, 6 and 3, 5,000 frames each): 0, 0 and 2,458 of some 1.3 billion interpreted.
- `--state-test`: the same after loading, 2200:3000 with every feature on, and 7900:8000 at stage 1's boss.
- `--rollback-test 4`, 3,400 frames with every feature on: every hash a plain run's.
- Online, two copies with late and lost packets: 4,996 frames the same on both sides, 255 rollbacks; in a second run both
  sides' music log has stage 1 played from frame 1,652 to a miss at 2,884 (2,992 frames the same, 107 rollbacks).
- The soundtrack's voices left out of a recording (`NAOMICOMP_SILENCE_MUSIC`): silence at the select screens and in stage 1
  but for the effects. A 997 Hz tone as `stage_1.wav`: it alone is what a recording of stage 1's music has at that pitch.
- The score readout's sums against the result screen, from one state at stage 1's boss: 40 breaks 200,000 and 53.80 left 0
  (15,000 to 215,000); the clock held at 20.56, 1,766,400; at -4.26, 1,721,990. With it on or off every frame's state is
  the same.

## Finding things

- Start = 0x8000, shot (button 1) = 0x0200, laser = 0x0100, speed = 0x0080 (`--press FRAME:COUNT:BITS`). The recipe in
  tools/explore.sh: free play and straight to the title, Start at 600, shot at 900, 1100, 1300 and 1500; stage 1 from
  about 1850.
- The credits: dumps at 0, 1, 2 and 3 coins gave thirteen words; 7 put into each, only 0x0C1B2180 made the start screen
  say 7.
- The warning: three dumps 50 frames apart; a word going down one a frame (385 at frame 700) reached 0 as the warning
  ended: the r14 of a sleeping task. Tasks (list head 0x8C14ECB4): +0 the frames to sleep, +4 messages (bit 0: end), +16
  the next, their registers from +0x20; a task sleeps by 0x8C07F1AC (r4 the frames).
- 0x0C1C7220: the game's frame count from the power on, never put back.
- What the play is at: bits at 0x0C1C7240 (1 and 2 the players' games, 4 a stage's introduction, 0x20 the demo, 0x40 the
  play on), logged through a whole game and the attract.
- The ship: moved by the stick in four runs from one state, two floats that followed; its circle is in the hit list.
- The border: 0x0C1C7248 (0, 1, 2), from dumps over a run that let every ship be hit. The stage: 0x0C1C7244 (0 to 5) just
  before it: held from frame 1000 to 1700, the game began at that stage (4 waits at its border select; 6 was seen
  first on yellow).

- The breaks: dumps around two breaks of 25 and 13 hits at stage 1's boss (kept at frame 7,700 with a save state; the laser
  tapped, then held, every 150 frames), and the result screen's code, found by its words (TOTAL BREAK).

## Next

1. Someone playing it by hand: the controls, the sound by ear, the speed against a board.
2. Widescreen.
