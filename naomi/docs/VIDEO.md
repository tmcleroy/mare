# The picture at the game's level

Today the games' SH-4 code is translated, and the picture is drawn from the PowerVR2 model: the tile accelerator's
parameter stream is kept as it arrives (`machine/pvr.cpp`), read into triangles with their ISP/TSP/TCW state and
textures decoded from video memory (`video/ta_scene.h`), and drawn on SDL_GPU (`port/gpu_render.cpp`, a texture cache
keyed by VRAM address and page generation). That is a model of the board's video chip, and a port should not ship
one.

The plan, as for cps2recomp (`docs/NATIVE_VIDEO.md`, `video/native.h`): the games'
graphics code hands a native interface its textures and polygons in its own terms, a renderer on SDL_GPU draws from
that interface, and the PVR model stays as the reference with a check comparing the two every frame.

This page has the inventory the work starts from (what draws, where, how often, for MvC2 and then CvS2), the native
interface proposed, the checks, and the order of work. Facts only: no game code or data goes into the repo. "Seen"
means measured in a run; "inferred" means read from the code's shape.

## Level 1 is native (2026-11-04)

Since 2026-11-04 the renderers draw each frame from what the games' graphics library hands the board, taken at the
library's own routines (`video/native_video.{h,cpp}`), not from the PowerVR model's registers and tile accelerator.
Reading Kamui's code showed the boundary is narrower than the list of entry points below suggests: everything the
library gives the PVR passes through four of its routines and the store queues.

| What | Where it is taken (MvC2 / CvS2) | What it carries |
| --- | --- | --- |
| Kamui's PVR register write (r4 offset, r5 value) | 0x0C213200 / 0x0C1561C0 | every register the library sets: the TA list init that opens a scene (TA_ISP_BASE and the rest, then TA_LIST_INIT), the render start's set (REGION_BASE, PARAM_BASE, FB_W_CTRL, ISP_BACKGND_T/D, the clips, the stride, FB_W_SOF1) and STARTRENDER, palette RAM when written a word at a time (MvC2 every frame), PAL_RAM_CTRL, the fog table, the flip (FB_R_SOF1/2) |
| the copy routine (r4 target, r5 source, r6 bytes) | 0x0C206A40 / 0x0C148CC0 | texels the CPU writes into video memory (MvC2's fighter tiles every frame and small textures, from NL's loader), Kamui's own writes there (clearing it at start-up; its other callers MvC2 0x0C22263E, 0x0C2137D0), the palette's dirty 16-entry banks (64 bytes to 0xA05F9000 + bank × 64) |
| the clear routine (r4 target, r5 bytes) | 0x0C206A94 / 0x0C148D14 | zeroes, wherever they go in video memory |
| the channel-2 DMA queue (r4 a request: +12 bytes, +16 source, +20 target) | 0x0C216B00 / 0x0C149AA0 | the frame's list buffers to the TA (target 0x10000000: the opaque list's end, the opaque and translucent modifier volumes, translucent, punch-through; their words as they are in RAM when queued) and texture loads (target 0x11000000 + the address) |
| the CPU's writes to the TA's polygon path | the store queues (`Naomi::Write`, CPU only) | the opaque list, streamed by NLOBJPUT during the frame |

Each hook is an SH-4 native call that records and declines, so the library's code still runs and the board still
gets its registers, DMA and interrupts. The records keep their own video memory, register file and scenes (the TA's
parameters in arrival order, one per TA_ISP_BASE, as the game builds the next scene while the last is drawn); at
STARTRENDER the scene at PARAM_BASE and that register file are the frame. Palette and render state need no hook of
their own: Kamui's render start (0x0C2254C0 / 0x0C167C00), palette upload (0x0C225838 / 0x0C167F78: PAL_RAM_CTRL and
all 1,024 words through the register write when the whole palette is dirty, else the dirty banks through the copy
routine), fog table upload (MvC2 0x0C217C4E) and flip (0x0C214076 / 0x0C158FF6) all write through the two
routines above. The census agrees: every CPU write to video memory in both recipes is made inside the copy routine,
and there are no CPU writes to the TA's texture or YUV paths.

Each routine is recognised by a CRC-32 of its bytes, in game.cfg as `video_register_write`, `video_copy`,
`video_clear`, `video_dma_queue` (address:bytes:crc). They are the same bytes in both games (the same Kamui build).
If any is missing or another version, nothing is hooked and the model draws as before. The hooks are put on when the
C++ boot has loaded the program, or, with the real BIOS booting (`NAOMICOMP_BIOS_BOOT=1`), at the first render after
the game's code is in RAM; until then, and for any render the records did not announce (a STARTRENDER with no scene
opened since the hooks went on), the model's frame is drawn and counted. The native frame starts from the board as
the boot hands it over (its registers; video memory, all zero then). What the software renderer draws into a frame
buffer goes into the native video memory as well as the board's, so a picture the game renders into a texture is in
both.

`NAOMICOMP_VIDEO_MODEL=1` keeps the model's lists as the renderers' input (and, since the next section, runs the model in place of
the native board).

### The shadow check

`NAOMICOMP_VIDEO_SHADOW=1` builds both frames at every render (the model draws) and compares:

- the scene digest (video/frame_digest.h: every triangle's ISP/TSP words, vertices, colours, and its texture's
  decoded contents, list by list), and the parameter words themselves (the digest leaves out modifier volumes, which
  are not drawn yet);
- palette RAM (all 1,024 words), the registers a render reads (PARAM_BASE, REGION_BASE, the frame buffer write and
  read registers, clips, ISP_BACKGND_T/D, ISP_FEED_CFG, the fog registers and table, TEXT_CONTROL, PAL_RAM_CTRL,
  PT_ALPHA_REF, GLOB_TILE_CLIP and the rest of the render start's set);
- the background plane (16 words where ISP_BACKGND_T points) and the region array (a tile's six words for every tile
  GLOB_TILE_CLIP gives);
- every 256th render, all 16 MB of video memory, page by page (what a later frame could read).

It prints the first 20 differences and, at exit, the counts.

Results (the recipes: MvC2 `--frames 3800 --coin 2300 --press 2450:10:8000` and `--press F:6:0200` every 90 frames
from 2600 to 3700: boot, attract, character select, a fight; CvS2 `--frames 3600 --coin 1700 --coin 1750
--press 1900:8:8000` and `--press F:6:0200` every 60 frames from 2100 to 3500):

| Game | Renders compared | Differ | From the model (no native frame) | Video memory compared whole / pages differing |
| --- | --- | --- | --- | --- |
| MvC2 | 2,932 | 0 | 0 | 12 / 0 |
| CvS2 | 2,921 | 0 | 0 | 12 / 0 |

Nothing in these recipes needed the fallback: the attract modes draw through the same routines, and neither game was
seen writing video memory in a way the records miss (YUV, the TA's direct texture path by the CPU, or CPU stores
outside the copy routine). Where the records cannot give a frame, the model's is drawn and counted: the BIOS's own
screens (with the real BIOS booting, before the game's code is in RAM; and its System Menu after the test switch,
when the routines' bytes are no longer the library's: MvC2 with `--switch 900:30:test`, 250 renders native and none
differing, then 1,148 from the model), or a STARTRENDER with no scene opened through the records. After any render
from the model, the native frame starts again from the board's video memory and registers at the next scene (the
records cannot vouch for what was drawn outside them). (`NAOMICOMP_BIOS_BOOT=1` did not reach a render in 6,000
frames of MvC2 here (with no game code, the hooks never went on), so the BIOS-era count is untested beyond zero.)

The hooks only read: the run's blocks counts and every render's digest (`--render-digests`) are the same as before
the hooks; `--frame-hash` (RAM and CPU registers every frame) is the same with and without the video_* entries
(1,600 frames of each game), and tools/check.sh passes for both games. Drawn from the native frame, every render's
digest over both recipes is the same as the model's, and the `--shot` pictures are byte for byte the same (MvC2 frames
1500, 2400, 2800, 3790; CvS2 1200, 1800, 2500, 3590).

Speed (naomi-headless, 399 frames of the fight from a saved state to the end of each recipe, runs alternating). CPU
time, the steadier measure on a machine other sessions load:

| Game | Model (user s) | Native (user s) |
| --- | --- | --- |
| MvC2 | 18.24, 18.04 | 18.23, 18.20 |
| CvS2 | 23.15, 23.07 | 22.86, 23.25 |

The same within noise (about 22 and 17 fps of CPU). Wall clock, three rounds: MvC2 model 8.4 / 7.1 / 9.0 fps, native
11.4 / 8.8 / 12.1; CvS2 model 8.2 / 6.6 / 8.3, native 6.6 / 7.8 / 9.6 (the load, not the path). The native frame
costs a copy of what the TA is given and of the texels written; the PowerVR model still ran beside it (the board's
list-end interrupts came from it). It is out of the default path since (next section).

### A game with no such routines: the frame taken at the board (2026-11-10)

Guilty Gear XX's graphics library is not the Capcom games' Kamui2 build: none of the four routines is in it, and it
has no one register-write routine at all (the census finds PVR register writes from 1,380 places, the render start's
in line at 0x0C0C6182-0x0C0C62CA) and starts its channel-2 DMAs itself (0x0C0C452C). game.cfg's `video_source = board`
takes the same frame where the library's work reaches the board instead: every PVR register write
(`NativeVideo::BoardRegister`, before the board acts on it, as a register-write routine is recorded before its own
store), the TA's polygon path from the store queues and from channel-2 DMA alike, and video memory as the bus writes
it (beside the model's while the model runs). Nothing is recognised by its bytes and nothing is hooked; the native
board then stands in for the model as for the other games. Over the game's recipe (`--coin 900 --coin 950 --press
1000:10:8000`, `--press F:6:0200` every 200 frames from 1300 to 2300, 3,100 frames: boot, the opening, select, a fight):
`--frame-hash` the same by default, with `NAOMICOMP_VIDEO_MODEL=1` and with the shadow; the shots byte for byte the
same; the shadow's 2,893 renders, 46,676 interrupt changes, 5,788 list ends, 263,284 register reads and 12
whole-video-memory comparisons with none differing. There is no render-end wait in C++ for it yet (its wait loop is
its own), and no level 2: its calls are not NL's.

Level 2 and widescreen for it (2026-11-10): the library's three quad routines (game.cfg `video_quad_put`) are every
quad the game draws; the lists it brings by DMA are placed in the scene as the DMA starts (`NativeVideo::BoardListDma`)
so each call's RAM output is found there. Its callers draw world and HUD alike, so `WideRules` tells them by the quad:
`video_wide_scene_calls` (a frame with the stage's pieces is a fight), `video_wide_hud_depth`,
`video_wide_screen_depth` and `video_wide_hud_small` (video/wide.h). The stage past the board's edges is the game's
own test widened (games/ggxx/src/wide_stage.h, which Guilty Gear XX and Accent Core both build; Accent Core's HUD frame is one quad, so only its text and tension gauges go to the edges: games/ggxxac/game.cfg). `NAOMICOMP_SCENE_DUMP=FILE:RENDER` lists a render's pieces (list, state
words, depth, box).

## The model out of the default path (2026-11-04)

By default the PowerVR model (`machine/pvr.cpp`: the TA's list parsing and storage, its register file, its video
memory) no longer runs. What the game can observe of the video chip is supplied by a small native part,
`video/native_board.{h,cpp}`, and video memory is the native frame's:

| What the game sees | Where it comes from now |
| --- | --- |
| PVR register reads (377,253 in the MvC2 recipe; the library reads TA_LIST_INIT back after starting a list, the board reads the display timing) | the native board's register file: every CPU write stored as the board stores it (the registers that start something are not kept; ID, revision, SPG_STATUS read-only) |
| the TA's list-end interrupts (ISTNRM bits 7-10, 21), raised the moment the packet arrives | the native board looks at each 32-byte packet's control word only: a header opens a list of its type, an end-of-list packet ends the open one; the second half of a 64-byte header or vertex is passed over. Nothing is stored or parsed into polygons. DMA to the TA goes to it 32 bytes at a time from RAM, without the per-word bus writes |
| DMA-end, render-end, vertical and horizontal blank interrupts | as before (`machine/naomi.cpp` schedules them; they never were the model's) |
| video memory (CPU writes, channel-2 texture DMA, PVR DMA, CPU reads: none seen) | one copy, the native frame's (`nativeVideo.state.vram`), written by the bus as the CPU and DMA write it. The records' own copies into video memory (copy, clear, texture DMA hooks) are left out then: the same bytes, written a little later by the library's own stores |
| the frame (scene, render registers, palette) | the library's records, as in level 1 |

**Kamui's render-end wait in C++.** 0x0C2184C0 / 0x0C15D3A0 (the same code; game.cfg `video_render_wait`, with
the poll it calls, `video_event_poll` 0x0C2166C0 / 0x0C15B0E0) reads its event counter (0x0C3A6CAC in MvC2, moved on by
the render-end interrupt) and loops: call the poll (entry 7 of Kamui's handler table, which is an `rts` in both games:
nothing is read, no register, no Holly status), count down a time-out (0x100000), and go round while the counter has
not moved. That was most of the CPU's work: 1,440 million blocks over the MvC2 recipe, 289 million without it
(CvS2 1,350 million, 209 million). A native call at the loop's head does, at once, the whole iterations that fit
before the CPU's run stops (`SH4::blockStop`: the next event, line or timer; nothing can move the counter before
then, the interrupt that does is taken between runs), and leaves what they would: the time-out count moved on by n,
r0-r4, PR, T and the three stack words as an iteration leaves them, n iterations' cycles. The block where the run
would have stopped, and everything after it, run as before. An iteration's cycles (39) are measured from the
guest's own first iterations (two in a row the same), so nothing about the cost is assumed. The code is checked
byte for byte at each call (the BIOS's menus reload RAM), and the interpreter (`--cpu interp`) is left alone. Over
the recipes: MvC2 1.2 million calls standing for 192 million iterations, CvS2 1.2 million for 190 million.

`NAOMICOMP_VIDEO_MODEL=1` runs the model in its place (and the guest's own wait loop): the reference.

### Fallback: the BIOS's screens

Where the library's records cannot give the frame, the model is needed (the BIOS's System Menu after the operator's
test switch draws with the BIOS's code, not Kamui's). The two take turns at the start of a scene (a TA list init on
the board, `Naomi::ListInit`): the native board goes on while Kamui's register write announced that list init (the
records opened a scene for it, the library's routines intact); at a list init it did not announce, the model takes
over, handed the register file, where the TA is in its stream, and video memory, and its TA starts the scene's list.
When the records announce a scene again (the game booted again after the menu), the native board takes over the same
way. A render the records did not give while the native board runs (not seen) is not drawn, and the model takes over
at the next scene until the records give a render again. MvC2 with `--switch 900:30:test --switch 1900:10:test`
(into the System Menu, then EXIT, the game boots again): to the model once at the menu, back to the native board
when the game starts; the menu's 1,021 renders drawn by the model; `--frame-hash` over 3,400 frames and the shots
(the menu at 1000, 1300, 1800; the game's warning screen after it at 3399) byte for byte the same as with
`NAOMICOMP_VIDEO_MODEL=1`.

### Checks

- **The same machine.** `--frame-hash` (RAM, CPU registers and cycle count every frame) over both recipes is the
  same by default, with `NAOMICOMP_VIDEO_MODEL=1`, with `NAOMICOMP_VIDEO_SHADOW=1`, and as before this change (MvC2
  3,800 frames, CvS2 3,600). tools/check.sh (translated code against the interpreter a block at a time, 1,600
  frames) passes for both games.
- **The shadow** (`NAOMICOMP_VIDEO_SHADOW=1`) now also runs the native board beside the model and compares: the list
  end each TA packet makes; ISTNRM as the native board would have it, at every change of the interrupt state and every
  read; every PVR register read; what each register write sets off; video memory read by the CPU (against the
  records' copy). With the level-1 comparison of every render (scene digests, registers, palette, background,
  region array, all of video memory every 256th render):

| Game | Interrupt changes | List ends | PVR register reads | ISTNRM reads | VRAM reads | Renders | Differ |
| --- | --- | --- | --- | --- | --- | --- | --- |
| MvC2 | 118,281 | 14,665 | 377,253 | 51,628 | 0 | 2,932 (12 whole-VRAM) | 0 |
| CvS2 | 97,494 | 14,610 | 364,721 | 41,643 | 0 | 2,921 (12 whole-VRAM) | 0 |

`NAOMICOMP_VIDEO_STATS=1` prints the counts (and which of the two ran at the end, how often they took turns, the
wait's calls) without the shadow.

Speed (naomi-headless, CPU time, on a machine other sessions load; the fight from a state saved at MvC2 frame 3400 /
CvS2 3200 to the recipe's end, 399 frames, three rounds alternating; and the whole recipes):

| Game | Model (user s) | Native board (user s) | Whole recipe, model / native board |
| --- | --- | --- | --- |
| MvC2 | 21.66, 21.31, 21.64 | 20.41, 20.60, 20.50 | 145.2 / 137.2 |
| CvS2 | 23.07, 23.17, 23.14 | 22.27, 21.89, 22.29 | 172.1 / 163.7 |

About 5% less CPU time in the headless runs, which spend most of theirs (about four fifths, by `sample` in MvC2's
fight) in the software renderer drawing every frame; what the change takes away is CPU-side work (the wait loop's
blocks, the TA's list storage, the second copy of video memory), so the windowed game, which draws on the GPU, should gain
more than that (inferred, not measured).

## Level 2: the library's calls (2026-11-04)

Above the board boundary, the library's own entries say what is drawn in the game's terms
(`video/library_calls.{h,cpp}`). Each is a native call at the routine's entry that records the call and declines (the
library's code runs as before), and one put on the return address (the caller's PR) that closes the record when the
CPU comes back there with the stack where it was:

| Call | Entries (MvC2 / CvS2) | What is recorded |
| --- | --- | --- |
| NL's sprite put | 0x0C1F1F10 / 0x0C131320 | r4's record, 16 words: +0 the texture slot, +4 x, +8 y, +12 z, +16 and +20 the scale (5/3 and 15/7 for MvC2's fighters: art drawn for a 384 x 224 screen on a 640 x 480 one), +44 a float the routine compares with 1 (inferred: the alpha), +48 the mode (0, 2, 4), +52 flags. MvC2's fighters (55 a frame); not called in CvS2's recipe |
| NLSPRITE's quad put | 0x0C1F55C0, 0x0C1F55F0, 0x0C1F5620 / 0x0C134270, 0x0C1342A0, 0x0C1342D0 (three tables) | r4 = 4 (the vertices), r5 the quad, 4 x 7 words (x, y, z, u, v, base and offset colour), x and y again on the stack: the HUD's text in both games, CvS2's fighters |
| NL's model draws | 0x0C1F1010, 0x0C1F1040, 0x0C1F1070, 0x0C1F10B0, 0x0C1F0E70, 0x0C1F0E90 / 0x0C130290, 0x0C1302C0, 0x0C1302F0, 0x0C130330, 0x0C1300F0, 0x0C130110, 0x0C130A50, 0x0C130AB0 (the last two only in CvS2's build) | r4 the model in RAM, fr4 (the fading variants' alpha), NL's current matrix (XMTRX: NL keeps it in the back bank, `frchg`), the caller's first stack words (the model walker's layer, below) |
| NL's texture loader | 0x0C1FBAA0 / 0x0C1289B0 | r4's descriptor, 15 words (+12 and +16 width and height, +20 bytes, +28 the video memory address, +52 the TCW), r5 the texels |
| NL's slot reload | 0x0C1E9270 / 0x0C128410 | r4 the slot, r5 the texels (MvC2's fighters' tiles, every frame) |
| NL's slot palette select | 0x0C1F2370 / 0x0C131780 | r4 the slot, r5 the palette bank |

(The list below had 0x0C1F0170 / 0x0C12F3F0 among the model draws: it only stores fr4 in a global, a value the model
walker works out for models with its flag 0x10.)

What a call produced at level 1 is what came out between its entry and its return: the TA stream's words (the opaque
list, which NLOBJPUT writes to the TA by store queue: their place in the scene is known as they come), the RAM it wrote
by store queue (`SH4::sqWatch`: the vertex buffers of the other lists), and video memory (the copy routine or a DMA it
queued). At the render the RAM output is found in the scene where its buffer's DMA put it, so every call names the
words of `renderData` it made, and the list they are in. Each routine is recognised by a CRC-32 of its first 32 bytes
(game.cfg `video_sprite_put`, `video_quad_put`, `video_model_draw`, `video_texture_load`, `video_slot_load`,
`video_slot_palette`; several of a kind with spaces). The hooks go on only while something uses them (widescreen, the
check): with the features off nothing is hooked and nothing is recorded.

**The check** (`NAOMICOMP_VIDEO_L2=1`): every call's output, copied at its return, must be the words level 1 has at
the place the call was mapped to, at every render; a call whose RAM output is in no list handed to the TA, or that
never returns, is counted; a texture load's video memory writes must be its descriptor's address and size.
`NAOMICOMP_VIDEO_CALLS=file` lists every call of every render (arguments, record, matrix, its words, list and screen
box). Over the recipes:

| Game | Renders | Calls (sprite / quad / model / texture / slot / palette) | Output compared (calls, words) | Differ | Not in a scene / never returned | Texture loads checked / differ | Scene words the calls made |
| --- | --- | --- | --- | --- | --- | --- | --- |
| MvC2 | 2,932 | 219,480 (14,033 / 85,930 / 108,361 / 10,157 / 512 / 487) | 203,739 / 78,139,688 | 0 | 0 / 0 | 10,102 / 3 | 78,139,688 of 78,396,048 |
| CvS2 | 2,921 | 279,317 (0 / 144,751 / 134,202 / 355 / 9 / 0) | 275,330 / 66,563,528 | 0 | 0 / 0 | 355 / 0 | 66,563,528 of 66,801,288 |

The three texture loads that differ are one kind (MvC2, frames 849 and 1575, from the registration 0x0C1E9110, large
textures): the bytes written are the descriptor's size but start
4 bytes after its address. Not looked into further (inferred: that path writes a word of its own first).

So the calls cover the scene: what level 1 has and the calls did not make is the lists' own headers and ends (the
buffers' first polygon header and the end-of-list blocks). The hooks only read: `--frame-hash` over both recipes is
the same with the records on as off (below).

## Widescreen (2026-11-04)

A 16:9 picture where the board's is 4:3, the same height: 107 more columns on each side of 640 (`video/wide.{h,cpp}`,
the toolkit feature `widescreen`: off, the HUD at the edges, or the HUD as on the board; off in Pure and Enhanced).
What makes it cheap: **neither game culls its stage at the screen's edges.** The scene's opaque list in a MvC2 fight
has hundreds of triangles wholly left or right of the board's picture (frame 4024: 221 left, 538 right, of 2,969), the
translucent one in CvS2's too (its crowd: 357 left); NLOBJPUT's model draws are not tested against the screen's
sides, and the sprites of a stage are drawn where they are. So nothing in the game's code is changed: the renderers
draw the same scene `side` columns further right in a wider target (`Pvr::wide`, `ta::Scene::Widen`), and what lies
past the board's edges shows. The fighters and the play are the board's (the camera and the walls are the game's:
the fighters stay within the board's columns; nothing was moved in the game's state), so it is the cps2recomp ports'
"invisible walls" kind of widescreen.

What is what comes from level 2 and game.cfg's `video_wide_*` keys:

| | MvC2 | CvS2 |
| --- | --- | --- |
| A fight (wide only then; other screens pillarboxed) | scene byte 0x0C2D9267 = 1 | scene byte 0x0C2076D8 = 1 |
| The model walker (draws a layer's models; the layer is the first byte of its stack, where a model draw's stack starts) | 0x0C025E4A-0x0C025F48 (layer from 0x0C025E08's argument) | 0x0C030458-0x0C0307F0 |
| HUD layers | 11 (life bars and their frame, portraits, the clock, the gauges' fill and level), 6 (the gauges' frames) | 5 (the top: bars, portraits, the clock and score), 6 (the bottom gauges) |
| Across the screen | | 9 (the diamond wipe between screens: stretched to the wide picture) |
| The stage | 5, and the big model from 0x0C026682 | 7 |
| HUD text (NLSPRITE quads from) | 0x0C026C12 (credits, score) | 0x0C02EBE0 (names, PRESS START BUTTON, credits) |
| Announcements (`video_wide_centre`: kept whole where they are) | in layer 11: READY, FIGHT, K.O., YOU WIN, the bonus tally | in layer 6: ROUND N, FIGHT, KO, the diamonds' wipe between rounds |

With the HUD at the edges each element goes to the nearer edge as a whole: a run of HUD calls from the same place in
the game's code (of the same model, for model draws) whose screen boxes nearly touch is one element (a word of text is
a quad a letter; a bar is a model and its end another call of it); an element whose middle is left of 272 goes 107
left, right of 368 goes 107 right, the clock between them stays. A single call that draws both sides (MvC2's HUD
frame is one model) is split strip by strip. A polygon over exactly the board's whole picture (a flash or a fade) is
stretched across the wide one.

**The announcements** (2026-11-05) are HUD calls too: CvS2 draws ROUND N, FIGHT, KO and the diamonds' wipe between
rounds as layer-6 models with the bottom gauges (and the FIRST ATTACK / COUNTER banners), MvC2 its READY, FIGHT,
K.O. and YOU WIN as layer-11 models with the life bars, all from the walker's one call site. Moved as HUD they came
apart, each letter or diamond to its nearer edge. Neither the layer nor the caller tells them apart, and the models'
addresses are only where the fight's files were loaded; where they are does: `video_wide_centre` (both games
240,120-400,360 of the board's picture) is the middle of the screen, and a HUD element with a strip in it stays whole
where it is, with the rest of the announcement: the same model drawn from the same place (the wipe's diamonds,
wherever they fly) and an element drawn next to one inside the middle's rows (ROUND's "1", a model of its own). Nothing
of the HUD proper reaches the middle: the bars and portraits are above row 110, the gauges below 430, the banners and
combo counts at the sides, and MvC2's HUD frame (one model over the whole screen, split strip by strip) has no strip
in it.

**What the library leaves out** (2026-11-10): NL's model draws test each model against its screen rectangle (four
floats in NL's globals: width, height, left, top, set once at start-up to 640, 480, 0, 0: MvC2 0x0C266D7C, CvS2
0x0C1AA5F8, game.cfg's `video_wide_cull`) and skip what lies wholly outside it, so a stage's pieces past the board's
edges (London's parked car, the carnival's rides, a moving prop as it leaves) vanished at the 4:3 edges of the wide
picture. The sprites are placed by the same rectangle, so it cannot simply be made wide: level 2's hooks make it the
wide picture's (left -107, width 854) while each model draw runs and put the board's back at its return (or at the
next sprite or quad put, or the frame's end, if a return is not seen). Over five MvC2 and six CvS2 stages in fights,
pictures with and without it differ only in the wide parts (up to 6,500 pixels a frame), never in the board's: the
fighters and the play are the same.

**Where the stage ends**: parts of a stage outside the board's 4:3 view were never made to be seen, and some stop
short of the wide picture's edges (CvS2's ice stage's sky is painted black in its top right; Nairobi's sky ends at the
top left; the Guilty Gear stages' ends). The wide picture is always the full 16:9 width in a fight, and those parts show
as the game left them. Until 2026-12-05 each frame measured how far past each edge the stage covered the picture (its
polygons, and the drawn picture read back from the GPU a frame later) and cut the picture there with black bars,
smoothed over half a second; the HUD followed the bars. In play the bars grew and shrank as the camera moved and the
HUD moved with them, which was worse to look at than a stage's unfinished edge, so it was taken out (with
`tools/check_wide_edges.sh` and `naomi-headless --edge-report`, which checked it).

The software renderer draws the wide picture too (headless `--wide N`, `--shot` writes it 854 x 480); the GPU renderer
draws into a target `side * scale` wider and the window presents it 16:9 (a 4:3 render in its middle: the BIOS's
screens, the model's frames, screens not shown wide); the window takes the 16:9 shape when the feature is switched on.
The training readout and hit boxes are drawn on the board's part of the picture (they line up with the fighters).

Seen in MvC2's fight (Ruby Heart and Hayato on the clock tower) and CvS2's (Ryu and Balrog in the desert), GPU
(the game binary, hidden window, `--features widescreen`, 2x: 1708 x 960) and software (854 x 480): the stage fills
the sides, the HUD sits at the edges as a whole, the wipe covers the wide picture, select and attract are
pillarboxed. CvS2's sky is a quad over exactly the board's picture: stretched with the rule above (before that rule
its top corners were black past the board's edges).

The cost: the feature off, nothing is hooked (the frame hashes and the CPU time are main's, below); on, the level-2
hooks, the views and the software renderer's wider picture cost CPU time (below).

Not done or not right yet:

- Projectiles and effects that leave the board's picture: the game may remove them at its edges (not checked).
- Fights only: MvC2's select screen (3D) looks right wide too but is pillarboxed with the rest.
- The window's software fallback (no GPU) shows the board's picture.
- Where the stage ends: a stage's unfinished parts past the board's 4:3 view show (black wedges, a sky that ends).
  Seen in the attract mode (2026-12-27, checked against 4:3): Dolphin Blue's sky, a slanted picture, ends about 50
  columns short of the wide picture's left edge, and its paler clear colour shows past it; Power Stone 2's storm
  backdrop in its opening ends short of the wide corners, white past it. Left as they are: the game's world running out.
- **The same machine.** `--frame-hash` over both recipes (MvC2 3,800 frames, CvS2 3,600) is the same as main's with
  the feature off, and the same again with `--wide 1` and the level-2 check on (the hooks only read). tools/check.sh
  passes for both games (1,600 frames). Again after the announcements and the stage's edges (2026-11-05): both
  recipes' hashes the same as main's with the feature off and with `--wide 1`.
- **The announcements and the edges** (2026-11-05), seen in the software renderer over arcade runs from saved states
  (`naomi-headless --cap` keeping player 2's health low, so each fight ends in a KO, every 15 frames): CvS2 on the
  desert, city, China, ice and Osaka stages (ROUND 1-3, FIGHT, KO, the wipes), MvC2 on the clock tower, cave, ship,
  snow, canyon, carnival and factory stages (READY, FIGHT, K.O., YOU WIN, the bonus tally), both HUD modes; and on the
  GPU (the game binary, hidden window, both HUD modes: CvS2's London round 1, MvC2's carnival READY and FIGHT). Where
  the limit sat over those runs (columns of 107 shown past each edge, median, left / right): CvS2 desert 66 / 67, city
  46 / 107, ice 107 / 47 (the wedge), China and Osaka 107 / 107; MvC2 clock tower, cave and snow 107 / 107, ship 74 /
  71, canyon 66 / 107, carnival 0 / 107 (its left is black past the board), factory 16 / 105.
- **Speed** (naomi-headless, user seconds for 399 fight frames from a state saved at MvC2 frame 4000 / CvS2 3200, three
  rounds alternating, on a machine other sessions load):

| Game | main | this, widescreen off | this, `--wide 1` |
| --- | --- | --- | --- |
| MvC2 | 25.68, 28.51, 30.07 | 26.64, 29.61, 30.61 | 35.92, 38.15, 38.84 |
| CvS2 | 24.55, 25.39, 24.07 | 24.58, 21.68, 25.45 | 29.98, 27.50, 30.91 |

Off, the same within the load's drift (MvC2's rounds 0.5-1.1 s higher each time, about 3%; CvS2's either way). On, the
headless runs' extra time is the software renderer drawing a third more pixels (it is about four fifths of their CPU
time); the level-2 hooks and the views are a small part of it (not measured apart). The window draws on the GPU.

### Fist of the North Star: the render's pieces for calls (2026-11-20)

HnK's graphics library has nothing level 2 can hook: every sprite goes through one routine (0x8C06C026), which puts a
polygon header from one global record (0x8C1CBAF0, by one of the routines at 0x8C15C798-0x8C15C9A0) and then the
vertices through 0x8C06BEBA, given a record of pointers, with the depth from a global (0x8C19F31C). Its callers are
a sprite-list walker that draws the stage, the fighters and the HUD alike. What tells them apart is the depth each
piece is drawn at (1/w, the same for a whole layer), read from the render itself: `video_wide_piece_depth = 1` makes
each of the render's pieces (a sprite, or a strip with its header: `OutputPieces`) a call (`PieceCalls`), its depth
the first vertex's 1/w, and the `video_wide_hud_depth` and `video_wide_screen_depth` ranges are then in those units.
On Stage 1: the stage 59990-62000, the fighters 43400-44301, sparks and dust about 23000, the bars, clock, portraits
and names 55900-56100, the BOOST and AURA gauges 21990-21999, the text (STAGE 1, the score, CREDIT(S)) at 1; the
round's introduction at 14920-14960 (BATTLE N's band of stripes and DECIDE THE DESTINY's darkening tiles and sliding
panels, across the screen; the words themselves at 14953-14959, kept where they are). `NAOMICOMP_SCENE_DUMP=FILE:0`
writes each render's pieces in turn (the file is left with the last), so a run that stops at a frame dumps that one.

What the piece mode changes in the view (none of it for the other games):

- A world piece between two HUD pieces parts them into two elements: the clock's frame is drawn with the bars, and
  the bars' dark part, which touches it, later in the translucent list, so without that the clock went left with
  player 1's bar.
- An element across the middle stays where it is (pieces, not one call drawing both sides): the CREDIT(S) line
  that free play's coins bring up under the fighters.
- A piece over exactly the board's whole picture is stretched whatever its depth: the KO's darkening is drawn at the
  text's depth.
- `video_wide_middle = 40`: the clock's frame is 280-360, so the band that stays is 40 columns each side of the middle
  (48 elsewhere), and both players' round marks (middles at 273 and 366) go to their sides.

Dolphin Blue (issue #52) uses the piece mode too, with two more rules (video/wide.h): `video_wide_hud_inside = 1 1`,
the pieces at a depth the HUD shares with the world (1: player 2's PUSH START BUTTON and the credits' line, and the
sea's polygons, which always reach far past the picture) that lie wholly within the board's 640 x 480 are the HUD's,
so player 2's prompt goes to the right edge as player 1's HUD goes to the left; and `video_wide_bands = 1`, a piece
across the board's whole width from its top or to its bottom edge (the black bands drawn as a stage begins and ends,
which slide away) is stretched across the wide picture, as a piece over the whole picture is. A second number lets a
band reach that many columns past either side (House of the Dead 2's story scenes draw theirs from -9.6 to 649.6:
`video_wide_bands = 1 16`).

The King of Fighters XI uses it with two rules of its own: `video_wide_hud_parts`, ranges of depth whose pieces are never
of one element (its clock's frame touches both sides' bars, and nothing of the world is drawn between them; each has its
own depths), and `video_wide_view`, where the game keeps its view's left edge and how far it goes. Its stages end where the
view stops, so nearer to an end than 107 columns the wide picture showed the background's plain colour past them; now the
world (all that is not HUD) is drawn moved over by what is missing (`Pvr::WideView::slide`), and the wide picture
stops at the stage's end as the board's does. The view is read as
a render starts: the scene's own (read as its lists were opened it was the step's before, and the stage's end showed a few
columns while the view moved). NeoGeo Battle Coliseum's stages have depth: their far parts go by slower than the fighters, so
moved over a column for a column the world ended up to 34 columns short of the wide picture's edge while the view was near an
end and not at it. A fourth number says how much is missing for each column nearer, in hundredths (50 there: moved over from
twice as far off).

The Rumble Fish uses the piece mode with `video_wide_view_at`, the same rule for a view kept as a float in a record made for each
match (its stages are 3D and most end a little past the board's picture at the view's own ends). In the keys' depths (one over
a vertex's z in the scene): the clock's frame and the bars' 2.3, the clock, the faces, the names and the round marks 2.2, the bars 2.1, the gauges
1.2-1.3, the text 0.1; the fighters 1.4, 1.7 and 1.89 (their shadows), the stage from 5 on. The frame round the bars and
the clock is three pictures of 256 columns, and a full bar crosses from the first into the one the clock is in: with the sides
moved to the edges it was cut. So the top row stays whole where the board has it (`video_wide_centre` from the picture's top),
and the gauges at the foot go to the corners. Two of its skies are no wider than the board's picture: their exact depths, which no other
stage has, are `video_wide_screen_depth`'s. One stage ends between the two pictures' right edges:
`video_wide_reach_depth` draws its last pieces out to the wide one's, their left edges where they are.

The Rumble Fish 2 uses the same keys. Its nearest floors come to the depths of its bars and gauges, so those are told by
`video_wide_hud_inside`: the pieces there that lie within the board's picture. One stage's back wall ends short of the wide
picture at the left: `video_wide_reach_left_depth` draws it out to that edge, its right one where it is.

Akatsuki Blitzkampf Ausf. Achse uses it with `video_wide_view_at` as well: its view is found through a pointer. The game leaves
out the squares of a stage that fall outside the board's 640 columns, so its two tests are widened while a match is wide
(games/ausfache/src).

The King of Fighters Neowave uses the piece mode with `video_wide_view`: its view's left edge is kept in the Neo Geo's columns, two of
the picture's each. Its HUD's depths are far nearer than anything of the stage's, and its clock, drawn after the left bars and
touching them, is told by its place (`video_wide_hud_alone`).

Samurai Shodown VI draws its stage smaller to show more of it as the players part (from 320 of its columns across to 444), so the
picture's columns to one of the view's change: `video_wide_view_right` is where the game keeps the view's right edge, and with
it the world is moved over by what is missing at the scale of that moment. Its stages are layers, the far ones a little wider than the
board's picture needs and no more: drawn smaller, near an end, up to 128 columns at one side had no sky. `video_wide_fill_depth`
has the depths of those layers: each range's pieces are one picture, drawn wider by as much as it falls short of the wide
picture (up to 15% there), and as it is where it does not, or where it does not fill the board's own picture. Its HUD's depths go by how many
pieces are drawn, which differs from stage to stage: so its clock is told from the words that touch it by its place,
`video_wide_hud_alone`. In the keys' depths: the HUD 2.2e-31 to 2.5e-31, the announcements and combo counts 4.4e-31 to 5.3e-31, the
flashes of a hit 5.3e-31, the players from 5.7e-31, the skies about 100,000.

The fight is scene byte 0x8C1A8EDA at 7, 8 or 9 (`video_wide_scene` takes several values now): stages 1-3 of an
arcade run had 7, stages 4 and 5 8, a two-player fight (a training session's) 9. The results screen and the black
between fights are under the same byte; `video_wide_scene_also` adds a second byte that must hold one of its values
too, the step within the scene (0x8C1C2E81, 2 to 5 from a round's fade-in to its KO), so the results are 4:3; and
`video_wide_scene_also_2` a third, 0x8C19F2AC at 0 (6 through the ending's pictures and credits, under the fight's
scene and step as well). The camera is an object at 0x8C19E99C (+8 the view's width, 640.0; +0x10 and
+0x14 its left and top) and the game centres its view by that width, so it is not touched: the stage's layers are
drawn as tiles out to about 75-180 columns past the board's edges on Stage 1 already, as far as the camera code puts
them (holding the width at 854 moved the whole view 107 columns, the fighters with it).

Checked headless (software renderer, 854 x 480): `--frame-hash` over the free-play recipe (3,400 frames) the same as
before with the feature off and with `--wide 1`; Stage 1's fight with both HUD modes; an arcade run with `--cap`
keeping player 2's health at 1 and player 1 walking right, through stages 1-8 (Heart, Shin, Mamiya, Rei, Jagi, Toki,
Thouther, Kenoh: BATTLE N, DECIDE THE DESTINY, THE TIME OF RETRIBUTION, KO, the HUD at the edges). With the camera
at a stage's end the picture has a bar on that side: the stage is not drawn past its wall (seen uncut on Toki's
stage, only a fighter's sprite past it). The GPU renderer (the game binary, hidden window, 2x: 1708 x 960): Stage 1's
fight and DECIDE THE DESTINY as the software renderer has them. `tools/check_wide_edges.sh` (since removed; GAME=fotns, LIMIT 1000: the
stages' black outlines count a few hundred pixels a frame) passed for all ten of player 2's characters, both corners
each (2026-11-20, one run at a time): Raoh's statue, Toki's waterfall, Jagi's, Shin's palace, Rei's and Mamiya's
fountain, Juda's palace, Thouther's pyramid, Heart's and Kenshiro's ruined city. Not checked: in a visible window; the ending and
GAME OVER after the last stage since the scene's step was added (before, they were drawn wide: 4:3 pictures in the
middle, one of the ending's skies stretched past its picture; the results screen, seen since, is 4:3); the title and
select screens are pillarboxed.

### The 3D games (2026-12-20)

Crazy Taxi, Virtua Tennis 2, Zombie Revenge, Initial D and Project Justice, all with the render's pieces for calls. A 3D world goes on
past the board's 4:3 edges as it is; what kept it from being drawn there, and what tells a wide screen from a menu:

- **The library's own test** (`video_wide_model_tests`). Sega's NL library leaves out each part of a model whose sphere
  lies outside the screen, inside its model draws: at the edges fences, houses and people were missing or came and went.
  The test is the same few instructions in each of the six draws (three in Virtua Tennis 2), reading the sphere from
  registers and the screen from four floats on the draw's own stack. `WideModelTest` runs before it, widescreen on, and
  makes the two the wide picture's. Nothing else reads them, and the instructions run as ever. It means more of the
  world is sent to the TA, so these games work (and cost) a little more with widescreen on. Initial D needs none of it:
  the NAOMI 2's geometry chip is handed everything.
- **Which screens are wide** (`video_wide_scene_solid`). A render with that many pieces in its opaque list is the 3D
  world: 300 for a court (a menu has up to 10), 100 for Zombie Revenge (up to 4; its choice of a fighter, 600, is left
  out by its mode byte), 2,500 for a race (a menu with a car in it up to 1,600, a race seen 10,000 to 21,000). Crazy
  Taxi has a mode byte.
- **The user tile clip.** Virtua Tennis 2 clips its world to the board's whole width, Initial D draws its mirror inside
  a clip and the road outside the same one. A clip to the whole width, and what is outside a clip, go on past the
  board's columns (`ta::TileSet`).
- **Scenes drawn into a texture.** Virtua Tennis 2 draws its replays into a 640-wide texture, with the last one blended
  in for the blur, and shows that on a quad. The wide scene goes into the texture narrower by 640/854 and the quad is
  stretched by as much, so a replay is wide with a quarter less detail across (`Pvr::WideView::squeeze`).
- **The HUD** is told by depth, or by depth and lying wholly within the board's picture where the world comes as near.

- **Project Justice** needed only to be told which screens are wide (300 solid pieces: a talk has 700, a fight 1,300).
  Its HUD stays where the board has it with either choice: its gauges are at the depths of the talks' text and its life
  bars at some of the arena's, so depth does not tell them. Only the stadium was seen.

- **Senko no Ronde** uses the piece mode, in matches only (the select screens stay 4:3). Its arenas go on past the board's
  edges as the game sends them. The HUD is told by depth, with the clock kept in the middle and the round's calls left whole
  where they are. A B.O.S.S. form's sky is its own, in strips as wide as the board's picture: those are drawn as wide as the
  wide one.

Not done: Street Fighter Zero 3 Upper, The Typing of the Dead and Melty
Blood have no widescreen, and Ikaruga, Under Defeat, Psyvariar 2 and Trizeal are made for a monitor on its side. Those games have no Widescreen row
(`HasWidescreen`: a game has it when its game.cfg says which screens are wide).

## How it was found

- `NAOMICOMP_VIDEO_CENSUS=1` (in the tree): which block and caller does each kind of video traffic.
- Temporary probes, not committed: a saved state in a fight (MvC2 frame 4000, CvS2 frame 3400, with the recipes in
  the census commit), then from it: a call counter (every `jsr`/`bsr`/`bsrf` target with its return address), a
  shadow call stack (return addresses with the stack pointer at the call, popped as the stack unwinds) printed at
  chosen addresses with their arguments, "skip" (return at once from a routine from the state's frame on, then a
  `--shot` 20 frames later: what disappeared is what it draws), a watch on store-queue flushes into RAM, and census
  counters for CPU reads of video memory and PVR registers.
- Comparing the two programs: 24-byte windows of MvC2's code looked up in CvS2's (code without its literal pools
  matches exactly where it is the same build). This gives each library routine's address in the other game.

## The library: Sega's NAOMI SDK, shared by both games

Neither game has its own low-level graphics code. Both link the same Dreamcast-derived SDK, whose version strings sit
in the program's data:

| Part | What it is | MvC2 | CvS2 |
| --- | --- | --- | --- |
| **KAMUI2** (NEC) | the PowerVR2 driver: TA list setup, vertex buffers, DMA to the TA, render start, flip, textures, palette, fog | "kamui2 Ver 16,3,2,0 Build:Jul 23 1999" | the same build |
| KAMUI-Darkness (NEC) | Kamui's companion (kmdk) | "kmdk Ver 1,3,0,0 Build:Jul 23 1999" | the same build |
| **NL** (Sega AM R&D) | "NAOMI LIBRARY Ver 0.9 AM R&D" (nlam): a Ninja-like layer over Kamui: matrices, the per-frame begin/end, the texture slot manager | build Dec 22 1999 | build Apr 10 2000 |
| **NLOBJPUT** | "NLOBJPUT Ver 0.99": draws 3D models (strips transformed with `ftrv`, lit with `fipr`, written to the TA by store queue) | Dec 17 1999 | Feb 21 2000 |
| **NLSPRITE** / libspr | "NLSPRITE Ver 0.2", "libspr Ver 0.2": 2D sprites (quads) | Dec 16 1999 | Feb 21 2000 |
| Shinobi sy* | syHw, syCache, sySq (store queues), syChain (DMA chains), syInt, syMmu, syG2, syTmr | Nov 1999 builds | Apr 2000 builds |
| nlam "NAOMI LIBRARY FOR AM" | "Version 1.22 ... Fri Jan 28 2000" (the arcade services) | yes | the same |

So the graphics library is shared and Sega's, not Capcom's. In MvC2 the SDK occupies the top of the program,
0x0C1E9000-0x0C227500 (Capcom's code is below, from 0x0C021000); in CvS2 it is 0x0C128000-0x0C169400. Kamui's code is
the same build in both (its routines match byte for byte, literal pools aside); NL, NLOBJPUT and NLSPRITE are later
builds in CvS2 but their routines mostly match too (the address table below).

### The frame, in the library's terms (MvC2 addresses; CvS2 in the table after)

One frame, as seen in MvC2's fight (frame 4000 on) and character select:

1. **Capcom's frame draws** into the scene the library opened at the end of the previous frame (below).
   - **3D models** (stage, and the HUD's life bars, timer frame and gauges, which are models too): NL's model draw
     entries (0x0C1F1040, 0x0C1F1010, 0x0C1F1070, 0x0C1F0170; r4 = the model in RAM at 0x0D0xxxxx-0x0D8xxxxx, r5 flags,
     r6 a state block) go to NLOBJPUT (0x0C1FBF40, 0x0C2021A0 and their inner loops 0x0C1FC320, 0x0C1FC680,
     0x0C2023E0, 0x0C202500, 0x0C202620, 0x0C202B00), which transforms each strip with the current matrix and writes
     TA vertex parameters 32 bytes at a time through the store queues. **Opaque polygons go straight to the TA**
     (store queue to 0x10000000): these are the "TA polygon words (CPU)" of the census. **Translucent ones go to a
     vertex buffer in RAM** (store queue to 0x0CF10000..). 30-110 model draws a frame in a fight.
   - **2D sprites**: two entries.
     - NL's sprite put, **0x0C1F1F10** (r4 = a sprite record, below): MvC2's fighters (55 a frame in the fight).
       Seen: skipping it removes both fighters and nothing else. It looks the texture slot up in NL's texture table
       (a u16 map at `*0x0C343A84`, 32-byte entries at `*0x0C343A94` holding the slot's ISP/TSP/TCW words), sets the
       TSP/ISP blend and filter bits from the record's mode and flags, rotates (sin 0x0C1EC2C0, cos 0x0C1EBD40) and
       scales the quad, and writes it into the translucent vertex buffer.
     - NLSPRITE's put, **0x0C1F55C0** (r4 = 4, r5 = a record on the stack; x, y on the stack as floats): text. Seen:
       skipping it removes the "CREDIT(S) 0" line and the score (pixels 266-565 x 12-26). It copies a prebuilt vertex
       block (0x0C1F5A98 / 0x0C1F59F8 via the copy routine 0x0C206A40) into the store queue.
   - **Shadows**: the fighters' floor shadows stay when the sprites are skipped; the opaque modifier volume list is
     4,256 bytes a frame (inferred: the shadows are modifier volumes).
2. **Textures for the fighters, every frame**: NL's slot load **0x0C1E9270** (r4 = slot 0x10.., r5 = the texels in
   RAM at 0x0CE6xxxx) is called before each piece is drawn (58 a frame), through 0x0C1FBAA0, which copies 512 bytes
   (a 32x32 4-bit paletted twiddled texture: TCW format 5) into video memory by the CPU through the 64-bit path
   (0x0C206A40 called from 0x0C1FBD6C; VRAM 0x417400 + 0x200 per slot). Then **0x0C1F2370** (r4 = slot, r5 = palette
   bank) patches the slot's TCW palette selector (bits 21-26). Seen: skipping 0x0C1F2370 recolours Hayato's sword.
   So MvC2's characters are drawn as a tile cache: each piece's 32x32 tile is uploaded and drawn again every frame,
   about 30 KB of texel writes a frame.
3. **End of frame**, Capcom 0x0C0283D6 calls NL's **0x0C1E9B20**, which calls in order:
   - 0x0C207BE0 (r4 = the pass's vertex-buffer descriptor 0x0C3543B8): closes the pass's lists (inferred: Kamui's
     end of pass);
   - 0x0C207780 → Kamui 0x0C219580: **hands the lists to the TA by DMA**: five requests built by 0x0C2252A0 (r6 source,
     r7 bytes, mask on the stack), queued by 0x0C216B00 and started by 0x0C216720 (SH-4 DMAC channel 2 + Holly
     C2DSTAT/C2DLEN/C2DST, census "ch2 DMA to the TA"):

     | Mask | List | Source | Bytes (frame 4000 / 4001) |
     | --- | --- | --- | --- |
     | 1 | opaque: only its end-of-list (the polygons came by store queue during the frame) | 0x0C226460 (32 zero bytes) | 0x20 |
     | 2 | opaque modifier volumes | 0xACF00000 | 0x10A0 / 0x10A0 |
     | 4 | translucent (sprites, text, translucent model polygons) | 0xACF10000 | 0x127E0 / 0xB3C0 |
     | 8 | translucent modifier volumes | 0xACFA0000 | 0x40 |
     | 16 | punch-through | 0xACFB0000 | 0x40 |

     Each buffer starts with a 64-byte header polygon of its list type (PCW 0x818C0002 / 0x828C0002 / ...).
   - a user callback (`*0x0C266BF8`, if set);
   - 0x0C207D80 → **0x0C2184C0: waits for the previous render to end**, spinning on 0x0C2166C0 (Kamui's event poll; it
     ran 64,000 times a frame at character select);
   - a user callback (`*0x0C266BFC`);
   - 0x0C2079C0 → 0x0C218F1E → **0x0C225300: TA list init** (soft reset, TA_GLOB_TILE_CLIP 0x13C, TA_ALLOC_CTRL 0x140,
     TA_OL_BASE 0x124, TA_ISP_BASE 0x128, TA_OL_LIMIT 0x12C, TA_ISP_LIMIT 0x130, TA_NEXT_OPB_INIT 0x164, TA_LIST_INIT
     0x144 = 0x80000000, then a read of 0x144) for the next scene (inferred: Kamui's begin scene);
   - 0x0C207820 → 0x0C21912C → 0x0C225300 again (inferred: begin pass). Hence two TA list inits per render in the census.
4. **In interrupt context** (Holly's interrupt → 0x0C215260 → 0x0C2154D6 → Kamui's event handler **0x0C222068**):
   - DMA end: the next queued DMA (0x0C222200 → 0x0C2169C0 → 0x0C216720), so the five lists go one after another
     without the main loop;
   - the last list in: **0x0C219B60, the render start**: palette RAM from a RAM shadow (0x0C225838, which writes the
     dirty banks; MvC2 writes all 1,024 entries every frame), fog table 0x200-0x3FC (0x0C217C40, every frame), the
     region array and ISP background (0x0C225720, 0x0C22575E, 0x0C225B06), then 0x0C2254C0 writes PARAM_BASE,
     REGION_BASE, FB_W_CTRL, FB_W_LINESTRIDE, FB_X/Y_CLIP, ISP_BACKGND_D/T, FB_W_SOF1 0x60, and **STARTRENDER 0x14**;
   - **the flip**: 0x0C219E3A → 0x0C214076 writes FB_R_SOF1 0x50 and FB_R_SOF2 0x54 (once a frame).
5. Per frame, everything goes through one register helper, **0x0C213200** (r4 = register offset, r5 = value; writes
   0xA05F8000 + r4); 0x0C21320A reads one.

**Nothing reads video memory; PVR registers are read, but only back.** (Corrected after level 1: the census counters
missed reads; the native board's shadow counts 377,253 PVR register reads in MvC2's recipe and 364,721 in CvS2's, the
library reading TA_LIST_INIT back and the board's display timing, all the same as the model's.) Over 20 fight frames in both games: the render-end and vertical-blank waits are on
counters the interrupt handlers keep in RAM (as the BIOS notes found: 0x0C3A6CAC). Nothing is drawn into a frame buffer
by the CPU in the fight; the 2 MB of 32-bit-path writes in the census (0x0C206A62 from 0x0C218198) are at start-up
(inferred: Kamui clearing video memory).

### Textures loaded by DMA

All texture loads go through NL's loader **0x0C1FBAA0** (r4 = a 60-byte texture descriptor: words +8 the TCW format
bits, +12/+16 width and height, +20 bytes, +28 the VRAM address, +52 the TCW; r5 = the texels in RAM), which writes
small ones with the CPU (0x0C206A40 from 0x0C1FBD6C, the 64-bit path) and queues larger ones for channel-2 DMA
(0x0C216B00 from 0x0C1FBD0E; census "ch2 DMA to textures"). Two callers:

- **0x0C1E9270, a slot reload**: MvC2's fighter tiles, every frame (above).
- **0x0C1E90A0, a texture registration**: at load, from NL's model texture list walk (0x0C1F1860, from 0x0C1F1B2A
  and Capcom 0x0C02AACE) and from Capcom's own loader 0x0C1F0A30 (called from 0x0C0278A8, 0x0C027C92, 0x0C027808).

MvC2 going from character select into the fight (frames 3773-3803): 5,204 loads, 1,804 of them by DMA; 3,400 were the
per-frame tile reloads. The stage's set, by format and size (TCW format, width x height, bytes): 848 of 4-bit
paletted 32x32 (512 bytes), 163 of 8x8, 162 of 16x16, and the rest 4-bit paletted from 8x8 to 128x64; 13 of RGB565
32x32. All twiddled. Loading spreads over about 20 frames (58-345 loads a frame). Character select DMAs a few
textures a frame; the fight none.

CvS2 in the fight uploads character tiles with the CPU only when a new one is needed (0x0C128ACE, inside its copy of
the loader, from Capcom 0x0C0334C4 in the fighter's draw: about 110 words a frame), and loaded 346 textures by DMA in
the whole 3,600-frame run (at loads).

### The layer above (Capcom's code)

MvC2, the fight (return addresses from the shadow stack; "seen" = the skip test removed it):

| Routine | Calls | What it draws |
| --- | --- | --- |
| 0x0C02C39A | → 0x0C0261EC, 0x0C026AE6 | the frame's whole picture (seen: skipping it leaves a grey screen) |
| 0x0C0261EC | → 0x0C026256 → 0x0C0262D0 → 0x0C029E22 → 0x0C02970C | the world's objects in order |
| **0x0C02970C** | 0x0C1F1F10 per piece (from 0x0C029AB2) | **a fighter** (seen: skipping removes both fighters, nothing else) |
| 0x0C0266B8, 0x0C026654, 0x0C026760 → 0x0C025E08 / 0x0C025E4A | NL model draws (0x0C025F30, 0x0C025F3C, 0x0C025ED0, 0x0C025E76) | the stage and the HUD's 3D parts: a node walker over a model tree, pushing NL matrices (0x0C1EE3B0, 0x0C1EDC40, ... ~130 matrix calls a frame) |
| 0x0C026AE6 | → 0x0C1F55C0 (0x0C026C12), 0x0C1F52B0 (0x0C026B08) | text: "CREDIT(S)", the score (seen) |
| 0x0C036568 → 0x0C028D42 | 0x0C1F2370 then 0x0C1E9270 per piece (0x0C028F30/38) | the fighters' tiles and palettes uploaded |
| 0x0C0271DE (0x0C0283D6) | 0x0C1E9B20 | the end of the frame |

CvS2, the fight:

| Routine | Calls | What it draws |
| --- | --- | --- |
| 0x0C036D98 (from 0x0C03B752, 0x0C021158) | → 0x0C0370D0, 0x0C0371FC, 0x0C036F5C, ... | the whole world (seen: skipping leaves only "PRESS START BUTTON") |
| 0x0C0370D0 → 0x0C03082C → 0x0C030EE0 / 0x0C0309AA | → 0x0C03367C | the fighters |
| **0x0C03367C** | → 0x0C033FF0 per piece, and the texture upload 0x0C0334C4 → 0x0C128ACE | **a fighter** (seen: skipping removes both fighters) |
| **0x0C033FF0** | 0x0C134160 (sets a global, `*0x0C2930F8` = r4: the next sprite's mode), then jumps to 0x0C134270 | one piece of a fighter: r4 = four vertices (x, y, z, u, v, ...) the game computed |
| 0x0C0371FC → **0x0C02EA60** | 0x0C134270 (0x0C02EBE0), 0x0C133F60 (0x0C02EA96) | 2D HUD: the names, "PRESS START BUTTON", the portraits (seen) |
| 0x0C036FCE, 0x0C036FFE → **0x0C030458** | NL model draws 0x0C1302C0 (from 0x0C03077C), 0x0C12F3F0, 0x0C130330 | the stage and the HUD's bars (seen: skipping the model draws leaves the fighters and the 2D text on black) |
| 0x0C0347BC (0x0C02113E) | 0x0C136290 (r4 = 0x84, r6 a table) once a frame | seen: skipping it cuts tiles out of the fighters' heads and the "ROUND 1" shadow (inferred: texture or clip setup for the sprite path) |
| 0x0C021110 | 0x0C129010 | the end of the frame |

The difference: **MvC2 draws its fighters with NL's sprite put (a record per piece; the library builds the quad), CvS2
with NLSPRITE's put fed with four vertices Capcom's code computed.** Both go to the translucent vertex buffer by store
queue. CvS2 uploads character tiles only when needed (0x0C128ACE, ~110 words a frame in the fight) where MvC2 re-uploads
every piece every frame.

### Entry points in both games

| Role | MvC2 | CvS2 | How known |
| --- | --- | --- | --- |
| PVR register write helper (r4 offset, r5 value) | 0x0C213200 | 0x0C1561C0 | census |
| TA list init (begin scene / pass) | 0x0C225300 | 0x0C15B540 | census, probe |
| NL end of frame | 0x0C1E9B20 (from 0x0C0283D6) | 0x0C129010 (from 0x0C021110) | probe |
| ... close the pass | 0x0C207BE0 | 0x0C14A940 | probe |
| ... DMA the lists (render) | 0x0C207780 → 0x0C219580 | 0x0C14A4E0 | probe |
| ... wait for the render end | 0x0C207D80 → 0x0C2184C0 | 0x0C14AAE0 → 0x0C15D3A0 | probe |
| ... begin scene | 0x0C2079C0 | 0x0C14A720 | probe |
| ... begin pass | 0x0C207820 | 0x0C14A580 | probe |
| DMA request (r4 request, r6 source, r7 bytes) | 0x0C2252A0 | 0x0C167AA0 | probe |
| DMA start (ch2 / PVR DMA) | 0x0C216720, the write at 0x0C2168EC | 0x0C1496C0, 0x0C14988C | census, probe |
| Kamui interrupt event handler | 0x0C222068 | 0x0C166908 | probe |
| Render start (palette, regions, STARTRENDER) | 0x0C219B60 → 0x0C2254C0 | 0x0C15EA40 → 0x0C167C00 | census, probe |
| Palette RAM from its shadow | 0x0C225838 | 0x0C167F78 | census, probe |
| Flip (FB_R_SOF1/2) | 0x0C214076 | 0x0C158FF6 | census, probe |
| NL model draw entries | 0x0C1F1040, 0x0C1F1010, 0x0C1F1070, 0x0C1F0170 | 0x0C1302C0, 0x0C130290, 0x0C1302F0, 0x0C12F3F0 | probe, skip |
| NLOBJPUT cores | 0x0C1FBF40, 0x0C2021A0 | 0x0C13AE60, 0x0C1436E0 | census, probe |
| NL sprite put (record) | 0x0C1F1F10 | 0x0C131320 (not called in the fight) | skip |
| NLSPRITE put (vertices) | 0x0C1F55C0 | 0x0C134270 | skip |
| NL texture slot load | 0x0C1E9270 → 0x0C1FBAA0 | 0x0C128410 → 0x0C1289B0 (0x0C128ACE) | probe |
| NL slot palette select | 0x0C1F2370 | 0x0C131780 | skip |
| copy routine (RAM / VRAM / store queue) | 0x0C206A40 | 0x0C148CC0 | census |

## What the native interface needs

The SDK is shared, so as in cps2recomp ("Capcom's video library, rewritten once") the work is done once in the
toolkit with each game's addresses in `game.cfg` (and a CRC of each routine's instruction words, operands left out,
to say the copy is the version the toolkit has). There are two levels to hook, and they serve different ends.

**Level 1, Kamui (the board boundary).** Everything the PVR is given passes through a handful of Kamui routines and
the store queues: the opaque stream (store queue to the TA during the frame), the four list buffers (the DMA requests
at frame end), the texture writes (the copy routine into video memory, and channel-2 texture DMA), palette RAM from its
shadow, the fog table, the render start's registers, the flip. A record per frame of those is exact and complete, and
it is what `video/ta_scene.h` already reads, so the GPU renderer can draw from it with no PVR model in between.

**Level 2, NL (the game's terms).** Sprites as records (slot, position, scale, rotation, colour, mode), text quads,
model draws (model address and matrix), tile uploads (slot, texels, palette bank). This is where "draw sprite N at
x,y" lives, and what features need (widescreen, higher resolution, sharper sprites, per-layer effects).

```cpp
namespace naomicomp::video {

// --- level 1: what Kamui hands the PVR, a frame at a time ---
struct TextureWrite {              // texels into video memory (CPU copy or ch2 DMA)
    uint32_t vram;                 // 64-bit-path offset
    uint32_t bytes;
    const uint8_t *data;           // the game's RAM (shared, read at draw time)
};
struct ListBuffer {                // one of the five lists, as parameters
    uint8_t list;                  // opaque, opaque modifier, translucent, translucent modifier, punch-through
    const uint32_t *words;         // the RAM vertex buffer, or the frame's store-queue stream for the opaque list
    uint32_t count;
};
struct RenderState {               // what the render start wrote
    uint32_t paramBase, regionBase, fbWrite, stride, clipX, clipY, bgDepth, bgTag;
    uint32_t palette[1024];        // from the shadow (MvC2: every frame)
    uint32_t paletteMode;
    uint32_t fog[128];
};
struct Frame {
    std::vector<TextureWrite> textures;
    ListBuffer lists[5];
    RenderState render;
    uint32_t displayed;            // FB_R_SOF1 at the flip
};

// --- level 2: the NL calls, in the game's terms ---
struct Sprite {                    // NL sprite put (MvC2 0x0C1F1F10): the record's fields
    uint16_t slot;                 // texture slot (NL's texture table)
    float x, y, z;
    float u, v, scaleX, scaleY;    // as the record has them (fields +4..+36; exact meanings to confirm)
    float angle, alpha;            // +40, +44
    uint32_t mode, flags, colour;  // +48, +52, +56
};
struct Quad {                      // NLSPRITE put (MvC2 0x0C1F55C0, CvS2 0x0C134270): four vertices from the game
    uint32_t mode;                 // CvS2: the global set by 0x0C134160
    struct { float x, y, z, u, v; } v[4];
    uint16_t slot;
};
struct TileUpload {                // NL slot load (MvC2 0x0C1E9270): 32x32 4-bit tiles
    uint16_t slot;
    const uint8_t *texels;         // RAM 0x0CE6xxxx (shared)
    uint8_t paletteBank;           // 0x0C1F2370
};
struct ModelDraw {                 // NL model draw: the model in RAM and the matrix at the call
    const void *model;
    float matrix[12];
    uint32_t flags;
};

} // namespace naomicomp::video
```

Where each hooks (both games, the table above): level 1 at the DMA request (0x0C2252A0 / 0x0C167AA0: source and
size per list), the store-queue flushes to the TA between begin pass and the opaque list's end, the copy routine when
its destination is video memory (0x0C206A40 / 0x0C148CC0) and the texture DMA path, the palette shadow at the render
start (0x0C225838 / 0x0C167F78), the render start (0x0C2254C0 / 0x0C167C00) and the flip (0x0C214076 / 0x0C158FF6).
Level 2 at the entries named above, which only read their arguments.

What stays shared memory: the vertex buffers (0x0CF00000-0x0CFBFFFF in both games), the texels the game keeps in RAM,
the models (MvC2 0x0D0xxxxx-0x0D8xxxxx; CvS2 0x0CAxxxxx), NL's texture table, the palette shadow. The records point
into them; nothing is copied out of the game's memory except what the PVR would have copied.

## The checks

- **(a) the interface:** each frame, the level-1 records turned into triangles (`ta::Scene::Parse` over the
  concatenated list words, in list order) must equal what `ta::Scene` reads from `Pvr::renderData` at STARTRENDER:
  the same triangles, ISP/TSP/TCW words and vertex values, list by list. The texture writes, applied to a copy of
  video memory, must leave the bytes every frame's TCWs point at equal to the PVR model's. The palette and fog copies
  must equal the registers. Any difference, or a STARTRENDER the records did not announce, fails the run.
- **(b) the pixels:** the GPU renderer drawing from the records against the same renderer drawing from the PVR
  model's lists, frame by frame (a hash of the read-back picture; `--frame-hash`).
- Level-2 records are checked against level 1: the quads a sprite record makes must be the translucent-list
  parameters the library wrote for it (each NL call brackets a range of the vertex buffer). Done (NAOMICOMP_VIDEO_L2,
  "Level 2" above): each call's output against the words level 1 has where the call was mapped.
- The hooks only read, but they are places translated code stops; a run's frame hashes must be the same with and
  without them (as cps2recomp's lifts).

## Surprises

- **MvC2 re-uploads its fighters' tiles every frame**: ~58 32x32 4-bit tiles (about 30 KB) written into video memory
  by the CPU, each followed by a palette-bank patch of its TCW, then drawn. A native renderer can take the texels
  from RAM at draw time and skip the VRAM copy, but the slot's VRAM address is still the texture's identity in the
  TCWs, and the GPU texture cache keyed by page generation sees those pages change every frame.
- **The opaque list is built live, the rest buffered.** Opaque model polygons go to the TA by store queue while the
  game runs; the other four lists are RAM buffers DMA'd at the end of the frame. The opaque list's end-of-list is sent
  by DMA as a 32-byte block of zeros.
- **The render start and the flip run in interrupt context**, from Kamui's event handler when the last list DMA
  ends and at the display's interrupts. The main loop never writes STARTRENDER itself.
- **MvC2 writes the whole palette RAM (1,024 entries) and the fog table every frame** at render start; CvS2's fight
  writes neither.
- **The HUD's bars and frames are 3D models** in both games (they vanish with the model draws).
- **Neither game culls its stage at the screen's edges**: hundreds of triangles a frame lie wholly outside the board's
  picture, so a wider picture shows the stage with nothing changed in the game (widescreen, above). The model walker
  says what a model is by its layer, which is how the HUD is told from the stage.
- Textures by DMA come only at loads (MvC2: 1,804 in the 30 frames into a fight); the fight itself loads none by
  DMA, only MvC2's per-frame tile reloads by the CPU.
- Nothing reads video memory; PVR registers are read back only (see the native board's counts). No raster effects: in the fight the only register writes are the
  per-frame set above (TA init, render start, palette, fog, flip). Render-to-texture was not looked for (FB_W_SOF1's
  values over attract mode and the select screens' effects: to do).
- Kamui's end-of-frame wait spins: 0x0C2166C0 runs tens of thousands of times a frame (it calls an `rts`). Since
  2026-11-04 its loop runs in C++ with the native board (above): four fifths of all blocks run over the recipes were
  this loop.

## Order of work

Sizes: S a session, M a few, L a week or more.

1. ~~**Level-1 records and check (a)** for MvC2 and CvS2~~: done 2026-11-04 (above: four Kamui routines and the
   store-queue stream; the shadow at zero over both recipes).
2. **The GPU renderer draws from the level-1 records**: done with 1 (the renderers take the native frame as they took
   the model's; texture identity stays the VRAM address and page generation of the native video memory). Still to do:
   check (b), the GPU's read-back picture from both inputs, frame by frame (headless runs the software renderer). S.
3. ~~**The PVR model out of the default path**~~: done 2026-11-04 (above: the native board; `NAOMICOMP_VIDEO_MODEL=1`
   and the shadow keep the model, and it draws the BIOS's screens).
4. ~~**Level-2 records**~~: done 2026-11-04 (above: the sprite put, quads, model draws, texture loads, slots; each
   call's output found in the scene and checked against level 1, none differ over both recipes).
5. **Features from level 2**: ~~widescreen~~ shown wide, done 2026-11-04 (above; the play is still the board's: the
   camera and the walls kept, as cps2recomp's "invisible walls"); still to do: widescreen's play (the camera's range,
   the walls, what the game removes at the board's edges), sprites and text drawn at the output resolution
   (point-sampled tiles, scaled once). L.
6. Attract mode, movies (inferred: Kamui's DMA routine has a path at 0x0C2168F2 that sets TA_YUV_TEX_BASE/CTRL first,
   for the YUV converter), the select screens' effects,
   and CvS2's other modes, each through the census once. S each.
