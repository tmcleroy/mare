# Beside the hardware, and beside emulators

The hardware here is a **Dreamcast**, measured by skmp: the same SH-4 and PowerVR2 as a NAOMI's and an Atomiswave's, not
the same board. Nothing has been compared with a NAOMI: no measurements of one were found to compare with. Measured
2026-12-04, with Flycast 2.7, MAME 0.289 and nulldc3 (the branch `skmp/refsw3`, 4f3efe1, whose renderer is `refsw3`; the
released 3.0.0-pre does not have it). How to repeat it: [tests/emulators](../tests/emulators/README.md).

## The picture

131 scenes of 69 games, as the polygons a game sends, 640 x 480. Pixels exactly the same as the console's:

| | On average | Best scene | Within 8 of 255, on average | Scenes with every pixel the same |
| --- | --- | --- | --- | --- |
| this project, at 1x | 100% | 100% | 100% | 131 |
| nulldc3's refsw3 | 100% | 100% | 100% | 131 |
| Flycast | 40.9% | 95.7% | 77.7% | 0 |
| MAME | 22.9% | 94.6% | 55.6% | 0 |

- **Which scenes:** of the 186 the renderer was worked on with, those that can be sent fairly. The console's format had to
  be the one the program reads back, and the polygons it sends had to give the console's picture when drawn by the chip's
  rules; so this project and refsw3 are the same in all 131 by the choice of them. What says that this project is exact is the
  test in [PICTURE.md](PICTURE.md): 594 of 600 scenes it had never seen, all 786 since.
- **Marvel vs. Capcom 2**, in a fight: this project and refsw3 the same in every pixel, Flycast in 49.9%, MAME in 13.1%.
- refsw3 was given the lists in video memory, as the console had them, not the polygons again.
- Flycast ran with its own defaults at the console's size, and its picture written to video memory, where the console's
  was read.
- **So:** closer to the chip than Flycast and MAME. **Not closer than nulldc3's refsw3, which is as exact.**

## nulldc3's refsw3 over all 786

The 131 scenes above were chosen partly because refsw3 drew them right. Over every capture instead (2026-12-05), it has
**all 786 the same as the console's in every pixel**: the 186 this project's renderer was worked on with, and the 600
others. Each capture was given to `refsw3-offline` as its video memory and registers, rendered, and the frame buffer
it wrote (FB_W_SOF1, in FB_W_CTRL's format) compared with the console's picture, the bottom line of a 480-line picture
left out as in `board_pixels`. Marvel vs. Capcom 2's scene is the same as well. So refsw3 and this project are as exact as each other
on all of them.

## The CPU and memory

Cycles a turn of a loop took (tests/emulators/loops.c), beside a console's:

| | Console | This project | Flycast | MAME | nulldc3 |
| --- | --- | --- | --- | --- | --- |
| Load, in the cache | 3.17 | 4.00 | 4.00 | 5.00 | 90 |
| Load, a new line | 18.42 | 19.18 | 4 | 5 | 90 |
| Load, a new row | 28.10 | 30.99 | 4 | 5 | 90 |
| Load past the cache | 18.40 | 19.18 | 4 | 5 | 90 |
| Store, lines to write back | 41.60 | 46.80 | 4 | 5 | 1 |
| Store past the cache | 10.12 | 10.02 | 4 | 5 | 1 |
| A system bus register | 18.00 | 18.18 | 1.43 | 1.24 | 0.06 |
| A PowerVR2 register | 76.00 | 76.18 | 1.43 | 1.25 | 0.06 |
| Texture memory, read | 97.75 | 95.18 | 1.43 | 1.25 | 0.06 |
| Texture memory, written | 23.75 | 23.99 | 1.43 | 1.25 | 0.06 |

This project's numbers were chosen from the same measurements, so this says that it has these costs and the emulators do
not, not how close it is in code nobody timed. The emulators were not made to have them. nulldc3 is its recompiler.

## The sound

The AICA's sound (its voices, envelopes, filters, LFOs, effects DSP, timers and interrupts) is the sample model of
[caique-rtl](https://github.com/skmp/caique-rtl) (skmp; MIT), built rule by rule from 85 test programs run on a
Dreamcast and their captures. Since 2026-12-05 naomicomp uses it as its sound chip (`third_party/caique_aica_model.*`),
in place of the MAME-derived one it had; what is naomicomp's own is the ARM, the C++ sound driver, the AICA's DMA and the
ARM's reset.

How it is checked (tests/aica):
- **The same chip as caique's model.** caique's 85 cases, built against naomicomp's AICA with the console run's
  envelope clock and noise generator taken at the cases' sync point (`tests/aica/run.sh`): all 3,173 files they write
  are byte for byte the ones caique's own model writes.
- **caique's checks against the console, on this copy.** Its ring-locked validators, run with naomicomp's copy of the
  model in place of caique's: `validate_s5.sh` PASS (eg_model 97/97 runs, eg_replay 5 x 4 streams, tail_cmp 12/12,
  mixs_write verdicts identical), feg_validate 9/9, filt_validate 265/265 (4,286,180 samples), filt_overflow 15/15 and
  12/12, dsp_coll 0 of 18 runs differ. Every sample of each of those streams is the console's.
- **Whole programs beside the console** (`tests/aica/score.py`, the cases' own captures, aligned at their first sound):
  174 of 988 capture streams the same in every sample, 23,358 of 134,883 text lines. These differ from the console by
  design, for caique's model as for this one: the envelope clock's phase is different every boot, and a filter keeps
  what came before. They are the measure that went from nothing to this: the MAME-derived chip wrote none of the
  captures (its DSP never produced the cases' marker words), 22,051 of 37,906 text lines, 308 files missing.
- **The games.** MvC2's and CvS2's recipes: the C++ sound driver beside the ARM on the new chip, 1,456,425 and 1,492,160
  pieces of work, none differ; the whole run's loudness -24.50 dB (MvC2; -24.65 before) and -12.20 dB (CvS2; -12.34),
  every 5-second stretch within 0.7 dB of before; the run the same twice, a save state loaded the same, rollback the
  same as a plain run.

Not checked: what follows the digital mix (the DAC, MVOL's and the direct outputs' levels, the stereo mix) cannot be
read back from a console, so caique marks it unverified; and nothing here was measured on a NAOMI (8 MB of sound RAM
where the Dreamcast has 2 MB; issue #53). No emulator was run on these cases.

## How long a scene takes to draw

From STARTRENDER to the end-of-render interrupt, over the 63 scenes whose time a console was measured to take:

| | Average difference from the console |
| --- | --- |
| this project | 13% |
| MAME | 39% |
| nulldc3 | 39% (always 7.5 ms, from its source) |
| Flycast | 40% |

Flycast and MAME were run and timed; this project's is its model over the same scenes ([TIMING.md](TIMING.md)). Not every
scene is closer here: Marvel vs. Capcom 2's took the console 8.2 ms, Flycast 7.5, this project 7.2.
