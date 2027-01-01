# The board's picture

At the board's resolution (1x, the default) the picture is worked out as the PowerVR2 does it, on the CPU, and only shown
by the graphics card (`video/board_raster.h`). 2x to 4x are drawn by the graphics card
(`port/gpu_render.h`), and so is a NAOMI 2 game's 1x, which is too much for the CPU. Beside the board's rules the graphics
card's drawing lacks: modifier volumes over translucent polygons and those that say what is outside them, translucent
polygons sorted pixel by pixel (they are sorted whole, with what is behind a solid part of one left out), bump maps, and
the exact rounding.

A graphics card cannot be told to do this. The PowerVR2 filters textures in 32nds of a texel, cuts every product to 8
bits by itself, counts 255 as 256 in a blend but not in a texture times a colour, sorts translucent polygons at each
pixel, and puts the finished picture in a 16-bit frame buffer with a dither of its own.

## What is done

- **Polygons:** a 32 x 32 tile at a time, hidden ones first; a sprite is one polygon of four corners.
- **Planes:** each value across a polygon in the chip's 24-bit setup, 16-bit coefficients and whole steps of the tile's
  grid, over 1/w with its divider's table.
- **Textures:** every format, the mipmap level as the chip picks it, the filter, the trilinear fade.
- **Colours:** the four shading instructions, the offset colour, the colour clamp, both fogs, every blend.
- **Order:** translucent polygons pixel by pixel, or in the order sent when the game asks; punch-through from the nearest.
- **The frame buffer:** the scaler (a three-line filter in many Dreamcast games), the format and the dither.
- **Shadows:** modifier volumes, with a polygon's second colours and texture inside one, or its own made darker.
- **The rest:** supersampled textures, the second colour buffer, tiles drawn in several passes, the limits of the chip's
  numbers (corners millions of pixels away), and what it does to the last line when the three-line filter is on.

**Not done:** bump maps (drawn white) and what the chip keeps from one polygon to the next with them, the second colour
buffer starting as the tile before, and the stuck alpha some blends leave. None of it is in any scene below.

The rules are what skmp's console tests found, written up in polly2-docs, and what the source of nulldc3's reference
renderer (refsw3) says of them. The code here is this project's.

## Check

`board_pixels` (tests/) draws a scene kept as video memory and registers and compares it, pixel by pixel, with what a
Dreamcast's frame buffer held. The scenes are skmp's polly2-rtl-data (not in this repository): 786 with a console's
picture. 2026-12-04:

- **All 786 have every pixel the same as the console's.**
- **600 of them had never been looked at** when they were first drawn, after the renderer was finished on the other 186:
  **594 were the same in every pixel**, and the other six had 1 to 1,258 wrong pixels. What was wrong was then put right,
  so the 786 are no longer a test of anything new: the 594 of 600 is the number to go by.
- **Marvel vs. Capcom 2**, the one game here in that collection (the Dreamcast version, in a fight): the same.
- The same from any number of threads.
- Of 192 scenes drawn again from the polygons as a game sends them, 170 are the same. The other 22 are ones the tool
  that writes them out (`tests/emulators/make_scene.py`) cannot: shadows, several passes, and a clip around a hole.

[ACCURACY.md](ACCURACY.md) has emulators over the same scenes.

Widescreen: the board's own 640 columns are the same, pixel for pixel, as without it; the sides are more of the stage.

## What it costs

The picture is worked out on the CPU. `SoftRenderer::Start` reads out all it needs of the board (polygons, textures,
registers), three threads draw the tiles, and the window waits only if they are not done when the picture is shown. The
games show a picture a frame after they send it, so the threads have about a frame's time. `board_pixels` fills video memory and
the registers with junk while a scene is drawn: the picture must stay the same.

How long the game stands still for a picture, in the window, in fights, on an M4 Mac mini with other work running
(`NAOMICOMP_DRAW_TIMES=1`; `NAOMICOMP_DRAW_AT_ONCE=1` waits for each picture there and then):

| | Median | Waiting for each picture |
| --- | --- | --- |
| Marvel vs. Capcom 2 | 0.9 ms | 4.7 ms |
| Capcom vs. SNK 2 | 0.9 ms | 5.3 ms |
| Fist of the North Star | 0.3 ms | 2.5 ms |
| Guilty Gear XX Accent Core | 0.2 ms | 2.6 ms |

The graphics card at 1x (`NAOMICOMP_GPU_1X=1`), which this replaced, holds the game up about as long: in the same Marvel vs.
Capcom 2 fight its whole call takes 0.9 ms, this one's 1.0.

A whole Marvel vs. Capcom 2 scene on four threads: 4.4 ms there, 4.7 ms on a Steam Machine (AVX2 is used where the processor
has it). Not measured on a Steam Deck.
