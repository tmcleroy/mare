# Trizeal (NAOMI, GD-ROM, set trizeal: Japan, GDL-0026): progress

Triangle Service's 2004 shooter, made for a monitor on its side as Ikaruga is. One player, or two together. Everything below was
seen headless; nobody has played it by hand, listened to it, or seen it in a window or with the GPU renderer.

## State (2026-12-26)

- Sound: the driver it uploads is translated (docs/SOUND.md section 8, `tools/check_sound.sh`), since 2026-12-27.
- The set: MAME's `trizeal`, the disc's SHA-1 as MAME lists it. The board's DIMM, the GD-ROM and its PIC key as Ikaruga's. Nothing in
  the toolkit needed changing.
- Boots in C++ (no BIOS) through the notice, the logo, the title and the attract show; the launch, the stages, their bosses, the
  game over.
- Picture: level 1 at the board (`video_source = board`), `rotate = 270`.
- Translated: random games, two players together and every stage from its start, 16 seeds of 20,000 frames each. The last seven, not seen
  before, had 1.9 million of 110 billion blocks interpreted; those are translated since.

## Facts found

All in src/trizeal.h, each with how it was found. Besides:

- **The stages** are scenes, a routine of its own for each, begun by one routine (0x8C06A056). The developers' stage select is still
  in the game, never reached; its table gave every scene. It has two second stages: the one stage 1 goes on to, and another, which
  plays, under the same name. Its STAGE_WATER_TEST is a ship on black, and is not offered.
- **Start** ends the launch before stage 1 (1,200 frames); the shot button does not.
- **The board's settings** are read as they stand, so the Board page holds them in the game's copy.
- **Hits**: your ship is a point. Enemies are spheres, one or many each, tested at the ship's height in the world; bullets are
  circles in the picture's plane.

## How each feature was seen (headless)

| Feature | How it was seen |
| --- | --- |
| Free play | nine credits kept, a Start takes one |
| Straight to the title | the title by frame 520 |
| Start at stage | the seven, each with its name and scenery |
| Straight to the boss | each stage to its boss's music: frames from the stage's start, with nothing shot, 8,000 (1), 10,800 (2), 8,300 (3), 9,200 (4), 31,400 (5), 21,000 (6), 9,700 (the unused one) |
| Can't be hit, infinite ships and bombs | 35,700 frames from stage 1's start through its boss and on |
| Hit boxes | on slow bullets, enemies and the ship, in pictures |
| Board page | the ships and the difficulty in the game's record as a game begins |
| Custom soundtrack | the songs asked for in the launch, the stages, at the bosses and the game over; only the voices 56 and 57 loop |
| One frame less, Draw at once, Newest controls | their two tools (docs/LATENCY.md) |
| Side art | the title, made by --make-side-art-here |
| Two players | both ships flying in stage 3, each with its stock and bombs kept |
| Online play | two copies over a fake link (50 ms, jitter, loss): 1,493 frames the same on both sides, 115 rollbacks |
| Save states, rollback | `--state-test 1900:2300`, `--rollback-test 6` |
| The translation | `make check`, `make check-rewrites`; 6,500 frames of a random game the same as the interpreter |

## Not there yet

- The ending has not been seen.
