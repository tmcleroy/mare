# Under Defeat (NAOMI, GD-ROM, set undefeat: Japan, GDL-0035): progress

G.rev's 2005 helicopter shooter, made for a monitor on its side as Ikaruga is. It has Ikaruga's features (issue #96):
a training page, practice point, rewind, online play, attract mode, score saving, the Screen option, the board's
settings and a custom soundtrack. Everything below was seen headless or in a hidden window; nobody has played it by
hand.

## State (2026-12-07)

- Boots in C++ (no BIOS) through NOW LOADING, the Japan-only warning (600 frames), the G.rev logo, the story, the title
  (from about frame 3300) and the attract demo, its ranking and the ADX logo; coins or free play; the start screen, the
  tutorial (shot skips it), the control setting (normal or reverse) and stage 1.
- The board's DIMM, the GD-ROM and its PIC key (317-5117-jpn) as Ikaruga's and Senko no Ronde's: nothing new in the
  machine.
- Picture: level 1 at the board (`video_source = board`; no routine hooks). The board draws 640 x 480 with the game's
  top at its right: `rotate = 270` (MAME's ROT270 too) turns it upright (port/turn.h), in a 3:4 window.
- Sound: the driver it uploads is translated (docs/SOUND.md section 8, `tools/check_sound.sh`), since 2026-12-27.
  Not listened to.
- Buttons: Shot and Bomb, as the game's tutorial card names them (button 1 and 2). The option (the helper that
  flies beside the ship) comes from the option gauge, not a button.
- Features:
  - Free play: credits at 0x0C12C4E0 (32 bits), kept at 9 when under 2. With credits, the game goes from the warning
    straight to its start screen (PRESS START BUTTON), not through the logo and the story.
  - Straight to the title (on in the enhanced preset): the warning's task (0x8C097798) counts its frames in its word
    +4 and ends at 600; a native call there puts the count at its end, so the warning lasts a frame. With free play
    the start screen comes at about frame 700 instead of 1300.
- Translated: the block list (20,541 blocks) from the boot, the attract, a game with coins and random play, and
  tools/explore.sh (recipe `undefeat`: three seeds of one and two players, the attract, the test menu). 38 blocks are
  not in the set's RAM at load (three at 8C00F400/FA00/FA26 as in Senko no Ronde, the rest the test menu's): translate
  with the recordings in work/undefeat/blocks-*.txt too. `tools/check.sh` 5,000 frames (free play, straight to the
  title, stage 1 with random play) the same as the interpreter, none of it interpreted.
- Save states: `--state-test 2200:3800` in stage 1 with random play, the same after loading.
- Side art: the title (frame 3400, the CREDIT(S) line cut off), stood up.
- **Training page** (session::kPage, issue #96):
  - Start at stage 1 to 5: the stage byte (0x0C1658D4, 0 to 4) is put at the choice while the scene byte
    (0x0C154DC5) is the start screen's (5: the start screen, the tutorial, the control setting). Stages 2 and 3 seen
    starting with their own scenery and names (STAGE 1-2 BATTLESHIP).
  - Straight to the boss: from a game's beginning (the scene from 5 to 10) run on unseen (Game::runOn) with the ship
    unhittable, until a boss's music starts (S1_BOSS.ADX to S5_BOSS.ADX at ADXT_StartFname), then the practice point
    set there. Seen in a hidden window: stage 1's boss (its timer at 57) reached at frame 9,964.
  - Infinite ships (record +0x11 kept at 3) and bombs (record +0x12 kept at 3), the records at 0x0C1658E4, 0x14 each.
  - Can't be hit: a native call just after the step's hit tests (0x8C06F5FA) clears each body's hit word (+0xDC, which
    the tests set), before the game looks at it. Until 2026-12-20 it was cleared at the ship's update, which is later:
    the step (0x8C06F5C0) had by then begun the hit stop (a byte of 30 at 0x0C1658E2, counted down a step each with
    nothing moving), so the game stood still for half a second at every hit. In 4,500 frames of stage 1 with shot held:
    no hit stops, where there was one at each hit before (24 in 6,000 frames).
  - Hit boxes (Ship and bullets, or Everything): the game's 16 hit lists (0x0C165C68, one per bit: a collider's +4 its
    bits, +8 what it tests against, +12 its shape, +16 the next, +52 the shape's kind: point, sphere, spheres in a box,
    a solid of flat sides, several colliders), found from the routine that sets the ship's hit word (0x8C071B04) up to
    the loop over the lists (0x8C070378) and the shapes' dispatcher (0x8C072654). The play is 3D: each shape goes
    through the game's camera (16 floats at 0x0C165784) and its projection (853.3 about the picture's middle, at
    0x0C10ECF0, read from where the models' points are drawn; the first version's scales, 885 and 931, were fitted to
    pictures and up to 9% out at the edges). A solid (the tanks, the turrets, the buildings) is drawn as the line round
    it. The lists are read as the next step's tests begin, when they are whole and as that picture was drawn, and shown
    with that picture (by the render its frame buffer holds), so slowdown does not part them. Seen on their things in all
    five stages, moving and still, with the picture turned each way.
  - Input display: S shot, B bomb, the stick as a keypad number.
  - Not found: a game-specific aid. The option gauge fills while the ship does not shoot (empty all of frames
    1,250 to 1,900 with shot held, full by 1,500 without); a float at ship +0x418 is 1.0 when not shooting, 0 when
    shooting, but holding it at 1.0 did not fill the gauge. No rank readout: the RANK on the continue screen is the
    score table's.
  - Slow motion and frame advance: the shared rows at the top of the page (#78).
- **Practice point** set, back and Replay seen in a hidden window (`--point-set/--point-back/--point-replay`): back
  at the point the picture is the point's. **Rewind** seen going back in stage 1.
- **Board page**: Difficulty (GAME DIFFICULTY: easy, normal, hard) and Player stock (3, 4, 5), held in the game's two
  copies of its settings (0x0C0F77DC and 0x0C166620, each stamped 0x20050919); stock 5 seen as four ships in reserve.
- **Custom soundtrack**: the music is CRI ADX streams from the disc's files (SELECT, CLEAR, GAMEOVER, S1_BGM to
  S5_BGM, S5_BGMLP, S1_BOSS to S5_BOSS, ENDING), not the driver's songs: native calls at ADXT_StartFname (0x8C05E7C4)
  and ADXT_Stop (0x8C05DD68) ask for the song by the file's name; the stream plays on voices 60 and 61, which are
  muted while a song of yours plays. Asked for in a run: SELECT at 802, S1_BGM at 1,147, S1_BOSS at 9,964.
- **Attract mode**: the board started again on its own show (`--attract-at`): INSERT COIN(S), the story, credits 0.
- **Score saving**: a score of 50,000 (poked) and a game over, then the program started again with the same saves
  folder: TOP 50000 on the next game. The board's SRAM (sram.bin) keeps it.
- **Screen** (Display page, the launcher's): stood up, or as the board sends it either way round, as Ikaruga's; the
  menu turns with the picture (Menu orientation). Until 2026-12-20 the menu was drawn on the board's picture before it
  was turned, so Auto showed it on its side in the window (`--menu FRAME:KEYS:shot.png` writes the menu's own picture,
  where it stood: `FRAME:KEYS:window:shot.png` writes the window). Seen in the window now: stood up, both ways as the
  board sends it, with a shader, and Ikaruga's.
- **Online**: two headless copies over a fake link (50 ms, jitter, loss) with random play, 3,999 frames the same on
  both sides, 325 rollbacks (tools/check_online.sh). `--rollback-test 4` over 3,000 frames with every feature on:
  all 3,000 frame hashes the same as a plain run's.
- **Translated again** with each stage recorded (Start at stage 1 to 5, 20,000 frames each, shot held, can't be hit):
  25,150 blocks. `tools/check.sh` 3,500 frames in stage 3 with every feature on, the same as the interpreter, 4
  blocks interpreted. `--state-test 2200:3100` there the same after loading.
- **Input lag**: 5 frames from a press (the stick, moving the ship) to the picture, five tries agreeing, as Ikaruga.

## Finding things

- Start = 0x8000, shot (button 1) = 0x0200, bomb (button 2) = 0x0100, right 0x0400 (`--press FRAME:COUNT:BITS`).
  The recipe in tools/explore.sh: free play, Start at 1400, shot at 1500 (skips the tutorial) and 1600 (takes the control setting);
  stage 1 from about 1800.
- The credits: dumps at 0, 1, 2 and 3 coins gave twelve words; poking 7 into each, only 0x0C12C4E0 changed what the
  attract shows.
- The warning: a word counting up a frame from the warning's start (dumps 50 frames apart); poking it ended the
  warning; `NAOMICOMP_WATCH` on it gave the routine that counts (0x8C0977A0 writes it, 0x258 the end).

- The stage: a byte from 0 to 1 between dumps in stage 1 and stage 2; poked to 1 before a game, the game began at
  stage 2. The scene byte: the one byte the same on every screen before a game and different in play, the story, the
  attract and the logos.
- The camera: tools in the scratch folder fitted the ship's screen place (its pink pixels' middle) to its collider's
  centre; a matrix at 0x0C165784 (its depth the third row) made the fit to within 10 pixels; the middle down the
  picture was then put at 320, where the bullets' points sit on their bullets (the ship's pink pixels lean to its tail).

## Next

1. A game-specific aid (the option gauge full, or a readout of it): the gauge's value is still to be found.
2. Someone playing it by hand: the hit boxes against real hits, the sound by ear, the slowdown against a board.
3. Stages 4 and 5 and the ending were only reached by Start at stage, not played through.
