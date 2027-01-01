# Initial D Arcade Stage (NAOMI 2 GD-ROM, export, set initdexp): progress

The first NAOMI 2 game (issue #111). Everything below was seen headless; nobody has played it.

## State (2026-12-10)

- Sound: the driver it uploads is translated (docs/SOUND.md section 8, `tools/check_sound.sh`), since 2026-12-27.
- The set: MAME's `initdexp` zip and the disc `initdexp/gds-0025a.chd` (World, Rev A). The PIC is `317-0343-com.pic`: its game file name
  is BFF.BIN, the small file on the disc that names INID.BIN. The deciphered header starts "Naomi2" (the C++ boot now
  takes it as well as "NAOMI").
- Boots in C++ (no BIOS) through CARD R/W INITIALIZE, PLEASE GET CARD, KICKBACK INITIALIZE (the wheel's motor), into the
  attract loop as Flycast shows it: Presented by SEGA, Created by Sega Rosso, the fiction notice, the title, the team
  logos, the night run on Akina with the AE86 (white over black, headlights) and the other cars, lit.
- What the NAOMI 2 needed (machine/elan.h, machine/naomi.cpp):
  - Area 2: both boards' registers at 0x085F6800 and 0x085F8000 (written to the one board), the Elan's registers at
    0x08800000, its command window at 0x09000000, its 32 MB at 0x0A000000.
  - The second board's registers (0x025F6800-0x025F9FFF) are its own, not a mirror of the first's: the game enables
    vblank on the first board and not on the second, and the mirror switched it off. The game also ANDs both boards'
    ISTNRM and reads the second's TA registers: the second board's interrupt causes are the first's, latched until
    its own acknowledge, and its PowerVR2 registers read as the first's.
  - The Elan's status (+0x74): a texture copy says it is done in bit 0, any other command in bit 1. The library's
    handler counts each as a finished piece of work and stops the game (border magenta, a loop at 0x0C1910AE) if one
    comes that it was not waiting for.
  - Its commands: the TA's passed through (unless the TA is waiting for a 64-byte parameter's second half); links
    run lists in its RAM (a list's last link is a jump: the chains are long); waits raise the list's end interrupt;
    texture copies from main RAM or its own RAM into video memory.
  - Vertex lists transformed in C++ and sent to the TA as strips: the instance's matrix, the projection (the game's:
    fx -579.4, tx 320, fy -579.4, ty 240; screen = f * a / w + t), the strips and fans joined as one strip as the
    hardware draws them, cut at the near plane triangle by triangle where they cross it. A list with no instance
    matrix is drawn as it is (the logos and titles). Culling turns round for a model that asks and for a mirrored
    projection: -fx and fy the same sign (the usual projection has them opposite; get this wrong and every polygon
    is culled from the wrong side, the logos vanish and the cars show their insides).
  - A vertex list sent while a modifier volume list is open is a volume's, whatever its own list type: the car's
    shadow under it (a 3-vertex opaque list sent into both volume lists) was drawn as polygons before 2026-12-22,
    out of step with the TA from there, and missing from the picture (VF4's PROGRESS, "The hang on a white screen").
  - Modifier volumes (the cars' shadows): each volume list's strips as TA volume triangles, cut at the near plane; the
    list that ends a volume (PCW bit 6) gives its last triangle the volume's instruction. Culled only in an open
    volume (the model's bit 28). A shadowed model (its PCW bit 7) turns its polygons' shadow bit round.
  - The model's user tile clip (its PCW bits 16-17) goes on its polygons: the rear-view mirror's scene is drawn inside
    the mirror's tile clip. Without it the mirror's scene covered the race view.
  - Lighting, per vertex in C++: parallel and point lights (distance and spot fall-off), the light model's masks and
    ambient colours, diffuse and specular routed to the base or offset colour, base over; no light model means a
    white ambient light alone. The material's constant colours (b0) skip it; environment mapping (e0) takes its
    texture coordinates from the normal.
  - The card reader (machine/card_reader.h, game.cfg `card_reader = sanwa`) on the SH-4's serial port, which now
    takes a device: Sanwa's protocol, no card in, the shutter closed.
- Playable as far as a race, headless: free play (the game's copy of the coin settings set to setting 26, the board's
  own free play, each frame: it shows FREE PLAY and Start begins), the card question, the card explainer, make, model,
  transmission, game mode, course and opponent, the story scene, the race on Myogi against Cole (HUD, timer, speed,
  position). Gas confirms in the menus.
- Widescreen (docs/VIDEO.md, "The 3D games"): a race (2,500 solid pieces or more) is wide, the mirror kept in the middle.
  Seen on Myogi against Cole, by night.
- Controls (src/game.cpp, from MAME's initd inputs): Start and View Change (player 1's 0x1000); the shift lever up and
  down as player 2's stick; the wheel, accelerator and brake on analog channels 0-2. On a pad: the triggers are the
  pedals, the stick steers, the shoulders shift, Y changes the view.
- The card (machine/card_reader.cpp): kept in the saves folder as card.bin (headless: `--card FILE`). Bought at the
  card question with View Change; the game takes a blank card from the stocker (B0) but writes it only at the game's
  end: it prints it (7C), writes all three tracks (53, 207 bytes), opens the shutter and ejects it. When the file is
  there, it is fed in when the game waits for a card (reads in capture mode '2' with the shutter open, at the card
  question): the game reads it, shows the saved data and goes on from there. Not at the shutter's opening: the game
  opens it at boot, and a card in then is one left behind ("PLEASE GET CARD"). `NAOMICOMP_TRACE_CARD=1` lists the
  commands.
- Issue #114: the board's rules on the CPU are too much for this game (a race on the M4 mini: 57-59 fps with nothing else
  on, 33-37 with 2 frames of run-ahead). Since 2026-12-21 its 1x is drawn by the GPU too (port/main.cpp's followScale;
  `NAOMICOMP_BOARD_1X=1` for the board's rules). `resolutionEnhanced` still puts it at 2x in the Enhanced preset.
- Speed: the code translated (block list, 31,352 blocks through the menus, the story and races). Menus run well over
  real time headless; a race's frames are mostly drawing (the board's rasterizer, the render time model, the Elan's
  lighting): measured 10-40 fps headless on a loaded mini, to measure again on a quiet one.
- Speed on the Steam Machine (2026-12-14, the game program at 2x on the GPU, alone): menus and logos 60 fps; the attract
  mode's 3D 49-58 fps, a race about 48 (before: 23-41). The main thread is the limit (busy ~89%, the rest waiting on
  the render time). What made it faster, the picture and every frame's hash the same as before (attract 5000-5900):
  the Elan's lighting done a vertex list at a time in SIMD-friendly loops (machine/elan.cpp: no specular power where
  the light does not reach or the offset colour is black, nothing lit for a list wholly behind the near plane); the
  render time worked out on a thread beside the GPU renderer's (machine/beside.h; only when the renderer keeps its
  pictures to itself, as the GPU's does); the GPU renderer keeping its lists' memory, sorting the translucent
  triangles' places, and looking a polygon's state up once. Left on the main thread: the Elan (lighting ~10%, its
  lists ~9%), the GPU renderer's parse (~10%), block lookup (~6%), sound (~5%).
- The Elan's vertex lists on a thread of their own (2026-12-14, machine/elan.h SetLater): the game's thread still does
  everything the game can see, at once and in order (the commands, the Elan's status, the list ends' interrupts, the
  texture copies, each list's place in the TA's stream, and the TA's own place in it: which list is open, a 64-byte
  parameter's half to come, the last header), and hands each list's transform and lighting to the Elan's thread with
  a copy of the list and its transform. The lists reach the TA in their places when something needs the TA's lists:
  a render's start, a list init or continue, a state saved. The game never waited for them in the attract mode or a
  race; 92% of the lists go to the thread (volumes and lists of under 3 vertices are made at once). Every frame's hash
  and the pictures the same as before (attract 5000-5900, a race 9600-10200, rollback 4 frames back every frame;
  Crazy Taxi 1,500 frames). Steam Machine, game program at 2x, the same run old and new: attract 3D 45-55 -> 54-59
  fps, a race 40-46 -> 47-56. `NAOMICOMP_ELAN_NOW=1` makes everything at once, as before. Left on the main thread in a
  race (busy ~92%): the GPU renderer's scene parse (~20% of it), block lookup (~10%), sound (~8%), the native video's
  copy of the TA stream (~3%).
- The render's time and the GPU's lists beside the game (2026-12-15): in a race the main thread waited at each render's
  start for the render-time sum (9-10 ms on the Steam Machine) and the GPU renderer (~8 ms) side by side. The time is
  now worked out on up to three threads besides (machine/render_time: the parameters read in order on one, each
  primitive's costs by runs of primitives, the tiles' lists by bands of rows, each tile's work by runs of tiles cut
  where a tile clears its depths), the same time on any number of threads; 6.0 ms a race scene -> 2.6 on the Mac. The
  GPU renderer reads the lists, the registers and the textures the lists name at STARTRENDER and makes its vertices
  on a thread of its own, drawn when the picture is wanted. The threads take the game thread's rounding (the SH4's
  code sets it; Crazy Taxi rounds toward zero at times, and its frames came out different until they did). Frame
  hashes as before: all 18 games 2,500 frames, Crazy Taxi 4,000, Initial D's attract and race with 0, 3 and 7
  threads; Initial D's 2x pictures at seven frames from the title to a race. Steam Machine, game program at 2x, the
  same run: a race 51-55 -> 57-60 fps, attract 60. NAOMICOMP_RENDER_TIME_THREADS=0 and NAOMICOMP_DRAW_AT_ONCE=1 give
  the old way.
- The render's time beside the game (2026-12-15): the sum is started at STARTRENDER on a thread of its own and the game
  goes on. Reading the parameters it finds the soonest the render can end (every tile that clears its depths takes
  kTileFixed, every primitive at least 15 of the ISP's clocks in each tile it is listed in: about 21 ms of a race
  scene's 32 by the end of the read); the CPU runs to a stop only when none of the render's three interrupts can come
  before it (Naomi::RenderBy), and the events wait in their places with no time until it is known, so every frame is
  as it was. A race never waits for it now. Also: the native video swaps its scene in at a render (no 4 MB copy), the
  GPU reads the scene where it is (the board waits for its lists before replacing it: Naomi::onReleaseScene), a TA
  packet is pushed a word at a time (it was a call to memmove each, then a memset), the scene lent to a render goes
  back by a swap (Initial D renders from two bases in turn: it was a copy of megabytes each render; a state save writes
  it where it is, the bytes as before), the Elan's thread takes every list waiting at once and is woken only when idle,
  the AICA's DSP keeps its decoded program, and each translation keeps the two blocks run after it (most blocks need no
  page lookup: +8% on the Steam Machine).
  Measured on a race driven properly (below): Steam Machine headless 65 -> 98 fps; the game program at 2x holds 59.9
  fps on the whole machine and pinned to two cores and their second threads (main: 58.2-58.7 and 50.8-52.1), its
  slowest frames 15.0-15.6 ms of the 16.7 there; two CPUs without their second threads 51-55 and one core 44-48 (in
  the old run). Frame hashes, saved states, pictures, sound (--wav) and rollback as before. The game thread is the
  limit (the Elan's, the GPU lists' and the render time's threads have room): the SH4's blocks about an eighth, the
  AICA and its DSP about an eighth, the TA's packets about a tenth.
- Reaching a race headless from boot (2026-12-15): Start at 2900, 3100, 3300 (bits 8000), Gas (200) for 6 frames
  every 150 from 3400 to 8050 (the menus), then Gas held from 8200; the race starts at about 8300 (GO). Steered (left,
  800) at 8915 for 25 frames, 9290 for 10, 9430 for 25 and 9620 for 20, the car races the rival at 83-135 km/h to about
  frame 10040, brushing the rail at times. Without the held Gas the car rolls backward from the line at 3-8 km/h (a far
  lighter scene: the earlier race timings were of that); with Gas and no steering it is against the rail from 8960.
- The attract mode's hang (fixed, src/game.cpp `AtFreeModel`): as the second title ends, the scene's end frees every
  place of its table of models, the empty ones too, and an empty one (r4 0) reads the BIOS ROM's words at 0x40/0x44
  as a model's header. That points into the frame buffer; where the pixel there had bits 8-11 = 5, the routine read
  the picture as a model and stopped at a trapa (0x0C161918) for ever, and the C++ boot had no exception entry. Now an
  empty place returns at once, as it does with any other pixel, and a trapa or illegal instruction goes through the
  BIOS's handler table as the BIOS's own entry does (runtime/hle_bios.cpp). Drawn at 1x through frame 13,000.
- The MIE: the game uploads its own program (hash 775B1B12). It is the BIOS's but for maple 0x86/0x21, which sends the
  lamps' message (32 01 00) joined to the periodic request, as Crazy Taxi's program does, and answers with the board's
  status after it (machine/mie_native.cpp, kOwnLamps; checked with NAOMICOMP_MIE_SHADOW against the firmware: no
  differences but the boot's busy answers). Before this the game saw no switches, coins or pedals: its parse of the
  JVS reply expects a report for the 0x32 first.
- NAOMI games unchanged: CvS2's frame hashes over 1,500 frames the same as main's.

- Infinite time (cheat, 2026-12-22): the race's clock is an object at r9 + 0x490 in the routine whose block starts at
  0x0C066142: +4 the step a frame (-100), +8 the time left (570,000 = 95 s at the start of the race on Myogi). Found by
  watching the HUD's copy (0x0DDF2744 in that race, written at 0x0C063D60) and then its source (0x0DCB9908, written at
  0x0C066142 each frame). The cheat gives the step back just before the block runs: TIME 95 held from the start to frame
  9600 (main: 82).

## Next

1. Compare more with Flycast frame for frame (the cars' shine, the headlight glow, fog, shadows); the race view's left
   32 pixels are darker than the rest (a tile clip?).
2. Two-volume polygons; bump-mapped vertices are drawn textured only.
3. Steering through a race (headless: a script that drives), the lamps; the race's speed: 60 fps on the Steam Machine
   (59.9 on the Steam Machine now, also on two of its cores; not tried on a Steam Deck. Left on the main thread: block
   dispatch, sound, the TA's packets, the GPU's drawing); a way to play without the kept card (the launcher or the
   menu: a new card, or none).
4. The second board's picture split (the tiler register at +0x30): one board draws all of it now.
5. Translation (tools/translate.sh), the launcher entry, the other NAOMI 2 games (Initial D 2 and 3, Virtua Fighter 4).

Headless runs call the game's code (its controls and free play) only with `--features` (e.g. `--features free_play`).

Debugging: `NAOMICOMP_ELAN_STATS=1` prints what the Elan did at the end; `NAOMICOMP_TRACE_ELAN=1` its registers, the
writes to both boards, the PowerVR2 register writes and anything it does not know; `NAOMICOMP_TRACE_LISTS=1` each
vertex list drawn (its words, first vertex on the screen); `NAOMICOMP_TA_DUMP=FRAME` (with `NAOMICOMP_VIDEO_MODEL=1`)
writes that frame's TA words to ta_dump.bin.

Reference: Flycast (in /Applications) runs the set with the naomi2.zip BIOS in its data folder; useful for what a
screen should look like. Its code is GPL-2: facts only, nothing copied.
