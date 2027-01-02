# Kaneko's board of three Z80s

One game: **Heavy Unit** (Kaneko / Taito, 1988), the World version (`hvyunit`). `boards/kaneko/` is the board, `games/hvyunit/` the game.

## The board

| Part | What it does | Here |
|---|---|---|
| Z80, 6 MHz | The game. Its program is in eight banks of 16 KiB, two interrupts a frame | `machine.cpp` |
| Z80, 6 MHz | The background, the scroll, the colours, and the game's questions to the Mermaid | `machine.cpp` |
| Z80, 6 MHz | The sound, one command at a time from the game | `machine.cpp` |
| "Mermaid": an 8751, 6 MHz | Reads the controls, the coins and the two rows of switches, and counts the credits | `cpus/mcs51/` |
| YM2203, 3 MHz | Three FM voices and three square waves | ymfm, `sound.cpp` |
| "Pandora" | 512 sprites of 16 x 16, in a picture of its own | `machine.cpp` |

The wiring, the Pandora's sprites and the Mermaid's place are after MAME (`hvyunit.cpp`, `kan_pand.cpp`, `mcs51.cpp`:
[THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md)). The FPGA core rm-KanekoPandora was read for facts, and not run.

## The code is translated

All four processors run C++ made from the player's own set (`translators/z80/banked.py`, `translators/mcs51/walk.py`). The share of the clocks that ran
translated, in plays by hands that exploring never had (`boards/kaneko/checks/native.sh`), 1 January 2027:

| Play | Game Z80 | Second Z80 | Sound Z80 | Mermaid |
|---|---|---|---|---|
| Attract show, then play by two hands (16,000 frames each) | 100.0000 % | 100.0000 % | 100.0000 % | 100.0000 % |
| Deep into the game, never hurt (two hands, 40,000 frames each) | 100.0000 % | 100.0000 % | 100.0000 % | 100.0000 % |
| The last boss, the ending and round again (two hands, 14,000 frames each) | 100.0000 % | 100.0000 % | 100.0000 % | 100.0000 % |

At every one of those frames RAM, picture, sound, program counters and clocks were the same as the interpreter's. 34,120 instructions of the game's
program, 7,106 of the second's, 2,777 of the sound's and 857 of the Mermaid's are translated. What was never reached is left to the interpreter.

The banked program is one function for each 4 KiB and bank: as one function it took a compiler almost five minutes.

## Time

| | Here | From |
|---|---|---|
| Pictures a second | 57.123 | A capture of a real board's attract show at 60 a second: it has to show some pictures twice, and how far apart says 57.11 |
| A line | 342 dots of 16/3 MHz, 15.594 kHz | Chosen to agree with the capture; the line rate is the one the board is known for |
| A frame | 273 lines, 224 shown | The same |
| The game's second interrupt | 85 lines after the blank begins | MAME's line. **Not known for the board** |
| Sprites | Two frames later than MAME shows them | The title: its letters are sprites, the fade behind them is the palette (below) |

`tools/reference/kaneko/capture.py` does both measurements. The title's fade goes red, green, nothing, blue, a
frame each. As the last letter comes in, ten showings on the board had the red step 8 times and the green 2; 32 here have the red 14 times and the green
18. A frame less or more would bring in the blue step or none at all, which neither shows. That the board has the red one more often may be chance (about one in
fifty), or a difference smaller than a frame that is not understood.

**Not proven**: the dot clock is inferred. No waits are made for RAM that two processors share, or for the Pandora's; whether the board has any is not
known. No slowdown was timed against a board. Where in the board the sprites' two frames come from is not known, and a delay of the whole picture
would not show in this. The colours are the 4-bit values spread evenly. How loud the FM voices are beside the square waves is ymfm's and MAME's
word; the capture has less bass, perhaps from how it was recorded.

## The game

- **Two players take turns**, one ship at a time, so there is no online play.
- **Practice tools** (`games/hvyunit/src/features.cpp`): a game starts at any scene from 1-2 to 5-5, out of harm, endless ships, full power. Start at
  scene sets the scene and has the game lose its first ship, which it gives back: the game then sets the scene up itself. The sixth stage is the last boss
  alone, and isn't among the choices.
- **Hit boxes** are the numbers the game's own tests use: the ship, its shots, the enemies, their bullets, and the ground that stops shots.
- **Board settings** are the two rows of switches. They are read at the power on.
- **Custom soundtrack**: the sound program keeps each voice's music under its effects, in tracks of their own, so the music can be left out of what is heard
  while a file plays and the effects stay. The board runs the same either way: RAM and clocks are the same at every frame. 23 songs; stage 5's is three
  tunes asked for one after the other (`music_parts` in `game.cfg`). An effect that takes a voice from the board's music is heard as the board has it.

## What was checked

- States, rollback, rewind and straight to the title (`boards/zn/checks/`), and recordings played again in six ways: plainly, with run-ahead of one and two
  frames, Early frame, rewind held, and the usual settings. Each was the same game at every frame.
- Nobody has played it by hand or listened to it.

## To build and check

The set (`hvyunit.zip`) in `../kaneko-roms`, or another folder with `KANEKO_ROMS=`:

```sh
make explore GAME=hvyunit       # plays it, finds its code, translates it into work/hvyunit (never in the repository)
make GAME=hvyunit               # build/hvyunit
make check-game GAME=hvyunit    # translated against interpreted; states, rollback, straight to the title
```

`mare-kaneko-headless` runs it with no window: `--watch`, `--songs`, `--shots`, `--hash-log` and the rest are at the top of `frontend/headless_kaneko.cpp`.
