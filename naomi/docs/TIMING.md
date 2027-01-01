# The board's time

What decides when things happen on the board, where each number comes from, and how it is checked. Nothing here has been
compared with a NAOMI yet: the numbers were measured on a Dreamcast, which has the same CPU and graphics chip.

## The PowerVR2's time over a scene (machine/render_time.h)

From STARTRENDER to the three end-of-render interrupts. It was a fixed 4 ms. Now the scene is gone through as the chip
does, a 32 x 32 tile at a time: the ISP's work (every triangle listed in the tile, a pass for each sorted layer), the
TSP's (each triangle seen set up, each run of its pixels started, each pixel textured at its format's rate) and the
tile's write-out, the three beside each other with the chip's queue between them, and the display's reads of video
memory taken out of the core's time.

The costs are from skmp's console measurements: dreamcast-tests (pvr-tests/timemeas) and polly2-rtl's docs/timing.md.
Two numbers are fitted or assumed instead: what a sorted layer's pass over the list costs after the first (3/16), and
that every punch-through layer is shaded (the texels are not looked at).

**Check:** `render_time_scenes FOLDER` (tests/) with the scenes of skmp's polly2-rtl-data, 63 moments of Dreamcast games
kept as video memory and registers with the time a console took (not in this repository). Average difference from the
console, 2026-12-04:

| | |
| --- | --- |
| this model | 13% |
| the fixed 4 ms | 60% |
| Flycast 2.7, run | 40% |
| MAME 0.289, run | 39% |

The emulators drew the same scenes and timed them ([ACCURACY.md](ACCURACY.md)). Marvel vs. Capcom 2's scene: 8.25 ms on the
console, 7.2 here, 7.5 in Flycast.

- The time is part of the game's state: the same on every machine, and from the native frame or the PowerVR2 model.
- One line in four of each tile is looked at (12.8% with every line, 13.0% with one in four).
- `NAOMICOMP_TRACE_RENDER=1` prints each render's time and work; `NAOMICOMP_RENDER_FIXED=1` is the old 4 ms.
- Not modelled: the user tile clip, texture cache misses by address, the tile accelerator writing during a render.

## The SH-4's time over code (machine/sh4_timing.h)

The SH-4 runs two instructions in a cycle when their kinds allow it, and waits for results that are not ready. The time
of each block of code is worked out from its instructions once: which pairs go together, what waits for what, the
branch at its end taken or not, for each way in (jumped to, or run on into). Translated code and the interpreter add
that same number as a block ends, so both give the same machine.

- **Where the rules come from:** the SH7750's hardware manual and the pipeline facts of skmp's shrike4-rtl, found by
  timing code on a Dreamcast. The code here is this project's.
- **Check:** every block of Marvel vs. Capcom 2 against shrike4-rtl's own timing unit (run under Verilator, not part of
  this repository): 436,102 of 436,212 timings the same. By its authors' account that unit matches a console on 1.79
  million timed points.
- **Not modelled:** what a block leaves unfinished for the next (a slow divide still running as the block ends).

## The caches, the bus and the board's chips (machine/sh4_memory.h)

The two caches' tags (what is in memory is always up to date; only the time is the cache's), one bus, the SDRAM's four
open rows, lines being fetched ahead, the store queues, and what a register or texture memory costs to reach. The
game's own loads and stores pay; this program's C++ looking at memory does not.

- **The board's settings** were read out of its BIOS as it starts (`NAOMICOMP_BIOS_BOOT=1` with a BIOS set): the waits
  are the Dreamcast's, but the board closes an SDRAM row a bus cycle later and its chips are larger (2 KB rows).
- **Check:** `cpu_time` (tests/): 16 loops a console was timed over, 0.9% apart on average. The numbers were chosen
  from the same measurements, so this shows the parts fit together, not that they are right elsewhere.
- **DMA:** the graphics chip's and the sound board's transfers take what a console's were measured at.
- **Guesses:** the time of the cartridge's registers and its DMA (no console has one: still 4 bytes a cycle), and of
  writes to the sound board.
- **Not modelled:** a DMA slowing the CPU down beside it, the SDRAM's refresh.

`NAOMICOMP_CPU_FIXED=1` is the old count (an instruction a cycle or so, memory for nothing). The C++ that stands in for
the games' file reads (docs/FILES.md) and the readable rewrites (docs/READABLE.md) are only used with it: they count the
old way, so with the board's time on the game's own code runs instead.

## Two games' slowdown (2026-12-26)

Marvel vs. Capcom 2 and Capcom vs. SNK 2, headless, two players' random play with health, meter and the clock kept full (so
more supers than a real match). A frame is missed when the game's own turbo countdown stands still in a fight; stops
of more than 6 frames are left out, taken to be the games' own pauses.

| | Fight frames missed | Pictures over a frame (16.7 ms) to draw | The same, were every picture 15% slower |
| --- | --- | --- | --- |
| mvsc2 (3 runs) | 0.5% to 1.0% | 0.5% (2 runs) | 1.3% and 2.0% |
| cvs2 (2 runs) | 0.4% and 0.5% | 0.2% (1 run) | 1.1% |

- **The cause looks to be the graphics chip, not the CPU:** the misses come in bursts, mostly every other frame, beside
  pictures of about 17 to 19 ms. With `NAOMICOMP_CPU_FIXED=1`, a CPU that waits for almost nothing, they were still there (the
  play is another then, so the counts do not compare one to one).
- **How sure:** the one Marvel vs. Capcom 2 scene timed on a console took 8.25 ms, 7.2 here. If the busy scenes are
  as far off, a board slows down somewhat more often than this, as the last column says. No footage or measurement of a
  board was compared, so nothing was changed.

## What is left before this can be called the board's time

A measurement on a NAOMI. Everything above is a Dreamcast's, with the board's own settings where they differ.
