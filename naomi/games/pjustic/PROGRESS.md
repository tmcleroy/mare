# Project Justice (NAOMI, M2 cartridge, set pjustic: Rev B): progress

Capcom's 2000 3D fighter, the sequel to Rival Schools (issue #47). Started 2026-12-05.

## State (2026-12-05)

- The M2 board's 315-5881 (machine/m2_cart.h, after MAME's 315-5881_crypt.cpp and naomim2.cpp): the board's 64 KB of
  RAM, the chip's address and subkey registers, its stream at ROM_OFFSET or DMA_OFFSET 0x4001FFFE (the header, plain
  and compressed substreams).
- The key is never stored: at load, on every core, M2Cart::SolveKey tries all 2^30 game keys against the first word
  of three of the game's streams (`m2_samples` in game.cfg: where the cipher text is in the ROMs and the subkey the
  game gives), which must decipher to FFFD, the header every one of the game's streams starts with. Exactly one key
  passes (two samples already give one). About 45 CPU-seconds: about 5 s on a free 10-core Mac, done before the game's
  first read (frame 694), which waits for it if not.
- The game copies a stream's cipher text from the ROMs to the board's RAM and reads it back deciphered: at frame 694
  subkey 923D (0x2682 bytes from 0x820000), then 3E41, B7AF, 9651 (0xC920 bytes each from 0x920000, 0x92C920,
  0x936E60). All four are plain (not compressed), header 1FFFF.
- Boots in C++ (no BIOS) through the opening's English story, the title, the mode select (Story, Free), the school
  select, the story's text and talk, the partner select and a match (Batsu against Wild Daigo, frame 7500 on).
- Free play: player 1's credits at 0x0C333EBC (32 bits), kept at 9 when under 2; Start then leaves the attract.
- Translated: the block list is from the attract, free play, Story mode and the first match with random play, and
  since 2026-12-21 tools/explore.sh's runs (training sessions on the stages, arcade, versus, the test menu: 41,915 blocks);
  `tools/check.sh` the same as the interpreter over 7,000 frames of a training session with random play and 9,000 of
  arcade play, none of it interpreted.
- Save states: `--state-test` the same over the cipher's first reads (650:900) and over long windows: 3000:5000 and
  7000:27000 (20,000 frames of random play in matches). `--rollback-test 1` with NAOMICOMP_ROLLBACK_CHECK=1 the same
  over 20,000 frames. Longer windows once differed (from frame 4320): the check's own fault, not the game's (PR #80:
  headless let a frame's controls go after 1,024 frames, and a window run again read them from freed memory).
- Sound: the driver it uploads is translated (docs/SOUND.md section 8, `tools/check_sound.sh`), since 2026-12-27.
  Not listened to.
- Nothing played by hand yet.
- **Training mode** (2026-12-21, src/pjustic.h, src/game.cpp): Start (two players in, player 1's controls choose all six
  characters, then the line-up screen goes on with any button), Start over with the sides swapped or not, ten stages, health,
  gauge and clock kept, input display, combo readout, frame data, its log and the meter, the dummy (guards, throw techs, four
  ways of getting up, recordings, the computer) and hit boxes. docs/TRAINING.md has what is missing.
- **Hit boxes**: the game tests upright cylinders about the bones (0C0D9124): two an attack, eight a body, one a thing thrown;
  the radii and heights are scaled by each fighter's size. They are drawn through the game's own camera and projection as the
  box each fills in the picture, with the picture of the step they belong to (runtime/shown_boxes.h). Not shown: throws, the
  volumes that keep the two apart, attacks against attacks.
- Checked (2026-12-21, headless unless said): the session from power-on to the fight; Start over and swapped sides; the ten
  stages; the dummy's guards, throw techs, getting up, stance and the computer at levels 1 and 8; the readouts' numbers;
  boxes through walking, jumping, a fireball and a hit. In the window program: the Training tab, Start from it to the
  character choice, and a fight with boxes, input display, combo readout, frame data and the meter drawn. With everything
  off the game's RAM is the same as before at frames 1500, 2600 and 3200 (window program), and boxes on or off leave the
  frame hashes the same. Not tried: recording and replaying the dummy, team attacks with the partners.

## Finding things

- Start = 0x8000, button 1 = 0x0200. The recipe in tools/explore.sh: free play, Start at 2600, button 1 at 2900
  (Story mode), 3300-3900 (the school) and every 150 frames from 4500 to 6900 (the story's text, the partner); the
  first match from about 7000.
- The streams the game deciphers: subkey 923D at frame 694 (the board's RAM filled from 0x820000), 2A04 at 2602.

- A two-player game: Start on both sides, then the characters: each player chooses three, and the first chosen fights.
- The arena has no walls: the fight stays about the middle and the arena moves under it (0x0C2F4E64 on).
- Batsu's light punch, by the frame data readout: startup 8, active 1, recovery 20; +1 on hit, +2 to +4 when guarded (+2 against Batsu, +4 against Akira).

## Versus check

Holding buttons 3, 4 and 5 (E0) or 3, 4 and 6 (D0) could send a fight to the board's SYSTEM MENU. The native MIE
passed the wire escape to the game, shifting the rest of the reply by one byte. The firmware removes that escape.
`mie_reply_test` checks the byte count and both players' button positions, then checks Newest controls against a fresh poll.

From `naomi/` after `make GAME=pjustic`, run this with `ROMS` set to the folder of sets.

```sh
for seed in 7 11; do
    NAOMICOMP_SET_LOG=1 build/pjustic/naomi-headless --game games/pjustic/game.cfg --roms "$ROMS/pjustic.zip" \
        --features free_play --random "$seed:600:3" --frames 18000 --no-draw
done
```

Look for a match result with both players still in. A reset to the system menu can still run all 18,000 frames.
On the translated Mac build on 2026-12-31, player 2 won at frames 17163 and 16420 respectively
(`result 2, versus 1` in the log).

## Next

1. Buttons named (the game's test menu), the board's settings in the menu, side art.
2. The picture: what level 1 at the board misses in a 3D game; widescreen's HUD at the edges.
3. Training mode's gaps (docs/TRAINING.md): the throws' range, guard counters, counter hits.
