# Sony ZN-1 and ZN-2, Taito's G-Net, and Namco's System 11 and 12

The PlayStation as an arcade board: R3000A, GTE, GPU, sound unit; 4 MB of RAM, 2 MB of video memory, the game in ROM, two CAT702
security chips and a small EEPROM. Each maker put its own board on top. `boards/zn/zn.h` has the memory map.

## The parts

| Part | Where | Notes |
|---|---|---|
| CPU | `cpus/r3000/` | The game's code translated to C++ ([RECOMPILER.md](RECOMPILER.md)), and an interpreter for what is left (`run.cpp` the fast loop, `Step` the plain one all must equal; `waiting.cpp` runs a loop that only waits in one go, to the same clock): load delays, the 4 KB instruction cache, the bus with its queue of stores, multiply, divide and GTE waits |
| GPU | `boards/zn/gpu.*` | Software, 1024 x 1024 |
| Sound | `boards/zn/spu.*` | 24 voices, envelopes, noise, reverb; 44100 Hz, stereo |
| DMA, timers, serial port, interrupts | `boards/zn/zn.cpp` | Events in the CPU's clock |
| Security, microcontroller | `chips/cat702.h`, `boards/zn/znmcu.h` | The keys come from the player's set |
| Capcom's half | `boards/zn/capcom.*`, `cpus/z80/`, `chips/qsound.*` | Z80 at 8 MHz, its command latch and NMI, QSound; run up to the present when a command comes and at each sound sample |
| Tecmo's | `boards/zn/zn.cpp` | Banks only: the sound is the PlayStation's own |
| Eighting/Raizing's half | `boards/zn/raizing.*`, `cpus/m68k/`, `chips/ymf271.*` | 68000 at 12 MHz, YMF271 |
| Taito's half (FX-1B, by Zoom) | `boards/zn/taito.*`, `cpus/mn10200/`, `chips/zsg2.*`, `chips/tms57002.*` | MN1020012A at 12.5 MHz, ZSG-2 (48 voices), TMS57002 (mixing, reverb, chorus); an FM1208 kept after the EEPROM, and a watchdog |
| Taito's older half (FX-1A) | `boards/zn/taito_fx1a.*`, `cpus/z80/`, `third_party/ymfm*` | A Z80 at 4 MHz and a YM2610B at 8 MHz with their own ROMs, a TC0140SYT between them and the PlayStation |
| Taito's G-Net | `boards/zn/gnet.*`, `runtime/chd.*` | A ZN-2 with its game on a PC card: the card (an ATA disk behind a five-byte key), the flash chips it is copied into, and the FX-1B's Zoom sound playing from those |
| Namco's System 12 | `boards/zn/namco12.*`, `cpus/h8/`, `chips/c352.*` | H8/3002 at 16.9 MHz (controls, clock, sound program), C352 (32 voices); a 4 MB program ROM, 2 MB banks, and ROM reads by DMA; Tekken Tag's key chip (KC044) sets the bank and where such a read starts (`zn.cpp`) |
| Namco's System 11 | `boards/zn/namco11.*`, `cpus/m37702/`, `chips/c352.*` | The older PlayStation graphics chip (`video = old`); the C76, an M37702 at 16.9 MHz (controls, sound program), 32 KB of RAM both processors see, C352; ROM banks of 1 MB, and no sound chip of the PlayStation's |
| Movies | `boards/zn/mdec.*` | The picture decoder: 512 clocks for each 8 x 8 block, as measured on five consoles (psx-spx), in the CPU's own clocks |
| As the front end sees it | `boards/zn/cabinet.*`, `frontend/hw_zn.h` | Controls, picture, kept states |

## Accuracy, in short

What each part was held against, and how it came out. The sections after this one have the details, and the tools make the numbers
again. MAME is never the judge here. **Game by game, with every known gap: [ACCURACY.md](ACCURACY.md)**, which is made from
`boards/zn/accuracy.toml` and each game's `accuracy.toml`: a new finding goes there, and how it was made here.

| Part | Held against | Result | Tool |
|---|---|---|---|
| Drawing: the picture | MiSTer's PlayStation core, simulated | The same pixel for pixel: 4,200 random commands, and play from the 23 games before the G-Net's (System 12's: but for what the core's memory cannot hold, below) | `tools/reference/zn-gpu` |
| Drawing: the picture, G-Net | MiSTer's PlayStation core with 2 MB, simulated | One frame of play or more from each of the eight games: seven the same to the pixel; in Psyvariar: Revision 2 to 7 pixels of some thousands are not, at the picture's left edge (not explained) | `tools/reference/zn-gpu` (`KIND=board`) |
| Drawing: the time, ZN-1 | A real console's log | Ten kinds of full screen, all within 2 %. Polygon set-up and shaded pixels are estimates | `zn-gpu/times.cpp` |
| Drawing: the picture, Psychic Force, Ehrgeiz, Fighting Layer | The same cores | Two frames of each: the same to the pixel in five. In the sixth, Fighting Layer's fight, two black bars are drawn with the chip's sideways flip, which the core hasn't got: 578 of 72,737 pixels, all black on both sides, differ in their mask bit | `tools/reference/zn-gpu` |
| Drawing: the time, ZN-2 | Video of a real board (Street Fighter EX 2) | Opening scenes within 8 frames in 250. One figure fitted | `tools/reference/zn-video` |
| Speed, System 12 | Video of real boards (three games' openings) | In step: Tekken 3 for 59 seconds, Soulcalibur for 56, Tekken Tag's film, title and first fight for 19, Fighting Layer's opening for 16, Ehrgeiz's rankings for 8. | `tools/reference/zn-video/beside.py` |
| Drawing, System 11 | MiSTer's System 11 core, simulated, with the board's 2 MB | The same pixel for pixel in five frames of six from the three games; the sixth differs only by the older chip's dithering, which the core leaves out | `tools/reference/zn-gpu` (`KIND=old`) |
| Speed, ZN-1 | Video of three real boards | Street Fighter EX Plus's opening in step for 32 seconds. RayStorm's 5 frames slow in 36 seconds, G-Darius' 6 fast in 45 (they were 17 and 25 fast: "A load behind a store", below) | `tools/reference/zn-video/beside.py` |
| Speed, System 11 | Video of real boards | Drawing fitted to one of them (board timing 8). Before that, in step: Soul Edge's opening for 14 seconds and its rankings for 5, a film of Tekken's for 9. Tekken 2: no video looked for | `zn-video/beside.py` |
| Speed, G-Net | Video of two real boards | RayCrisis' opening: each scene within a frame or two for 18 seconds. Psyvariar: Revision's whole show, 97 seconds: 5,806 to 5,816 frames to the board's 5,791. The card's speed is fitted to these; the start-up before them is too short here (below) | by hand, below |
| System 11's C76 | Nothing yet | Not shown: the processor has its maker's published timing | |
| System 12's H8/3002 and C352 | Nothing yet | Not shown: the CPU has its maker's published timing, the sound chip is MAME's | |
| 3D maths (GTE) | A real console's log | The same bit for bit: 1,150 random commands | `tools/reference/zn-cpu` |
| Processor, bus, DMA, timers | A real console's clocks | 757 of 873 times the same to the clock | `tools/reference/zn-cpu` |
| ROM speed, ZN-1 | The same console's rule, at the speeds each game sets | Not timed on a real ZN-1 | |
| ROM speed, ZN-2 | Video of two real boards | EX 2's opening loads within a frame; Rival Schools within 3 frames for 50 seconds. Two later loads in EX 2 some 10 frames short | `tools/reference/zn-video` |
| Order of register accesses | MiSTer's whole ZN-1 core, simulated | The same 3,331 accesses over the first 0.4 seconds | `tools/reference/zn-board` |
| PlayStation sound | MiSTer's ZN-1 core, simulated | The same sample for sample, but for six places where psx-spx's measurements are followed | `tools/reference/zn-spu` |
| QSound | The chip's own program, on Jotego's DSP16 | The same sample for sample: 60,000 in each of the seven Capcom games | `tools/reference/zn-qsound` |
| Taito's effects chip, YMF271, ZSG-2 | Nothing independent exists | Not shown | |

## Exact, and shown to be

- A run is the same every time, and the same after a save state at any frame (`boards/zn/checks/state.sh`), and after one saved to its
  slot's file and loaded in a fresh program, as a player does.
- Rollback leaves nothing behind (`boards/zn/checks/rollback.sh`).
- The bench cannot read picture memory back, as Fighting Layer does each frame, nor go on after Ehrgeiz's last uploads: Fighting Layer's frames are
  compared from after that upload on, with the picture memory our own chip had there; Ehrgeiz's up to their first upload (10,685 and 9,660 words).
- **What the GPU draws is what MiSTer's PlayStation core draws, pixel for pixel** (its VHDL simulated: `tools/reference/zn-gpu`):
  4,200 random commands of every kind, and two or three frames from each of the twenty games on the ZN and System 12. The core has 1 MB of
  memory, so both sides were run with 1 MB; in three games' frames that puts a texture under what is being drawn, and the
  commands traced there are the same when run alone. In Tekken 3 a third of the polygons have their texture in the
  upper megabyte: with those left out three frames (3400, 5000, 7400) are the same to the pixel, and with them 0.2 to 0.9 % of it is not. Tekken Tag Tournament (6000) and
  Soulcalibur (900, 1500, 3000) are the same to the pixel too; but nearly all of Soulcalibur's textures are up there, so its textured
  polygons were left out, and rest on the random commands. Left out: the mask test of uploads and copies (unfinished in the core).
- Since then the core with 2 MB (`KIND=board`) has been run on a frame of play of Tekken 3, Tekken Tag Tournament and Soulcalibur with every texture in
  place, and on two frames each of the other games as they are gone through ([ACCURACY.md](ACCURACY.md) says which): the same to the pixel in all of them.
- **The sound unit is the ZN-1 core's, sample for sample** (`tools/reference/zn-spu`): random voices, pitches, envelopes, sweeps,
  noise, echo and interrupts, and 4,000 samples of play from nine games. (The other five start no voice in the part logged.) That
  is with `ZN_SPU_AS_CORE`, a build for this test only: in six places the core and the measurements published in psx-spx part, and
  the game follows psx-spx. They are the rounding of the interpolation, the top pitch, where a slow attack bends, what level a new
  note starts from, the steps of the noise's rate, and the echo's two filters, which that core leaves out and which can be heard.
- **The QSound chip gives what its own program gives, sample for sample** (`tools/reference/zn-qsound`: the program run on
  Jotego's DSP16): 60,000 samples from the first note in each of the seven Capcom games. It needs the chip's ROM, `dl-1425.bin`:
  many sets carry it, else MAME's `qsound.zip` or `qsound_hle.zip` beside the game's. Without it the games play with plain panning in place of
  the chip's filters. Left out: its three ADPCM voices, which none of the seven plays there, and half a sample's wait, once, when
  a game loads new filters.
- **The 3D maths (GTE) is a real console's, bit for bit**: 1,150 random commands, all 64 registers after each, from the log in
  ps1-tests (`tools/reference/zn-cpu/gte_log.cpp`).

## Measured against a real console

RobertPeip's PSX repository has programs that time the CPU, the bus, DMA and the timers, with his own console's clocks (a
7502, PAL) beside. `tools/reference/zn-cpu/run_exe.cpp` runs them on our board. 757 of the 873 times are the same to the clock:
all of them for multiply, divide and the GTE, loads from RAM, ROM and every register, code run from the BIOS, the timers' reading,
and DMA in one piece. The rest:

- Three or more stores in a row to ROM's space or the sound unit: one or two clocks short (72 of the 116).
- A list of drawing commands: two to four clocks short for the whole list; each piece of it is right. The program is held up by
  it as if its pieces were evenly spaced.
- Many stores to RAM in a row (up to two clocks in 56), code run outside the cache (one or two), timers read at the clock
  they wrap.

The status register of an interlaced picture is his console's too (`TimingGPUSTAT_Vsync480i`): fourteen changes of the field and
odd-line bits in the same order, whatever line the picture was changed at, and as many lines apart: fields of 262 and 263 lines. The
clocks differ by the 0.9% his PAL crystal does.

**The RAM's refresh is half a guess.** That it comes every 256 clocks is published (psx-spx); that the RAM is gone for 5 is not. His
averages of long runs allow 3 at most in one load test from most starting points (5 passes from some), and ask for 5 or more in a
test of stores. Bloody Roar 2 needs 4: with interrupts off it counts out three waits of 1.1 million clocks, and if it comes back a
line and a half early its next wait never ends. MiSTer's core has no refresh. Runs of six or more stores are still up to 3% quicker than his.

The rest of his picture times are not compared. Bytes and half words written to the chip's registers are another matter: 52 of
91 values read back alike; the serial port's and the interrupt mask's unused bits are most of the rest.

These are a console's. A ZN-1 has the same chip at the same rate, with its own ROMs at the speeds each game sets, which are
followed. The ZN-2 is another matter: see the next section.

## The ZN-2 beside footage of real boards

Nobody has published a ZN-2's times, so they come from two videos of real ones, counted a frame at a time: Street Fighter EX 2
(Japan 980312) recorded straight from the board at 60 frames a second (youtube.com/watch?v=4Gl7uU63VWA), and Rival Schools
filmed off a television (yCV-3JZD8d8). `tools/reference/zn-video/compare.py` does the counting; the videos are not kept here. Before this the opening of EX 2 ran at half the board's speed here.

| EX 2 | Board | Here, before | Here |
| --- | --- | --- | --- |
| Loads between the opening's scenes, frames | 63, 63, 62, 62, 63 | 78, 77, 76, 76, 77 | 63, 62, 62, 62, 63 |
| The opening's scenes | 209, 210, 230, 247, 210, 208 | 417 for most | 209, 209, 222, 239, 209, 207 |
| Title | 509 | 572 | 514 |
| Load before the title | 106 | | 95 to 96 |
| Load before the demo fight | 76 | | 67 |
| Demo fight | 971 | 1010 | 953 to 976 |
| Load before the rankings | 68 | | 52 to 70 |
| Rankings | 1260 | | 1176 to 1189 |
| Load after them | 60 | | 46 to 55 |

From the demo fight on the last column is six rounds of the show. The fighters and the stage are chosen by chance there, and the board's were not those of
our first round, so only the first two of those loads can be held against the board's. The set is the video's, Japan 980312 (`sfex2j`), which is not one of the
games here; the world's `sfex2p` shows another opening.

- **ROM**: the banked ROM is read 16 bits at a time, though the game sets 8, and the ROMs' waits are counted in the CPU's own
  50 MHz clocks. Of the ways tried (8, 16 or 32 bits, the system's clocks or the CPU's) only this one gives the opening's loads.
  It was chosen by EX 2 alone; Rival Schools then stays within a few frames of its board for over a minute of its attract show,
  where it slipped 78 before.
- **Drawing**: the later chip is taken to do all of it at its CPU's 50 MHz, not at the console's 33.87, as this board's ROMs and film
  decoder turned out to. What is left to fit is one figure: a polygon is set up in 0.85 of the estimate, chosen by EX 2's opening. (Until
  Ehrgeiz came two were fitted, the set-up and the cost of a piece of texture, and what a pixel costs was left at the console's clock.)
  Ehrgeiz speaks for it: it draws its bars and clock last and cuts a frame short that isn't done in time. With the two fitted figures they were
  there in 34 of 120 frames of a round; now they are in all of them, as on the board. Ehrgeiz was not used to choose the figure.
- A CPU at 44 or 47 MHz fits worse than one at 50. Its RAM is taken to cost as many of its clocks as a console's.
- **RAM slower beside this CPU** was tried, as the same memory at 50 MHz might be: a clock more for each load, two more, one more for a store or a cache line.
  One more for each load brings RayCrisis' start-up (below) and EX 2's opening loads to their boards', but then EX 2's title takes 524 frames to the board's
  509 and the load before it 128 to the board's 106. No one figure fits, so none is used.
- **Not explained**: the loads before the title and the demo fight, 10 and 9 frames short.
- Strider 2 was looked at as well, but it is filmed by hand at 30 frames a second: too coarse to measure from.
- The ZN-1 keeps the console's figures: the next section.

## The ZN-1 beside footage of real boards

The channel まほちん keeps captures of many boards' attract shows, taken from the boards themselves at 30 frames a second, some from power on. By `beside.py`
(how many frames apart the video's count and ours are; the same number all the way is the same speed):

| Game | Video | Before | Now |
| --- | --- | --- | --- |
| Street Fighter EX Plus, seconds 25 to 57 | EEh08VcO6do | in step within a frame | in step within a frame |
| RayStorm, its opening, seconds 35 to 71 | ZchahRZ1WOo | 17 frames fast | 5 slow |
| G-Darius, its opening, seconds 44 to 89 | eAahrg-ySRw | 25 fast | 6 fast |

    beside.py sfexp EEh08VcO6do.mp4 --from 3 --for 62 --ours 500:5200 --crop 438:358:102:0 --every 20 --rate 59.817
    beside.py raystorm ZchahRZ1WOo.mp4 --from 34 --for 40 --ours 1500:5600 --crop 438:358:102:0 --every 20 --rate 59.817
    beside.py gdarius eAahrg-ySRw.mp4 --from 34 --for 60 --ours 1500:6500 --crop 440:358:104:0 --every 20 --rate 59.817

These are counted at the board's own 59.817 pictures a second, which is what the videos show: in scenes where nothing is missed the counts
stay the same distance apart (18 seconds of G-Darius', 10 of RayStorm's). An earlier count at 60 made both games' faults look larger.

### A load behind a store

RayStorm and G-Darius ran about 1 % fast here. Where they slipped said what it was: not everywhere, but in one of G-Darius' loads, 9 frames
too short (give or take one), and a frame every second or two in busy scenes. That load is 95 % one routine that unpacks pictures,
in the CPU's cache, from RAM to RAM: no drawing, and hardly any ROM. So the CPU's own time was short.

The RAM keeps a page (1 KB) open behind a store. The model had a store to another page pay for closing it, three clocks more than one to
a page not open, as the console's times show; a load from another page paid nothing. Now it pays the same three. No figure was fitted: it
is the one that was there.

| | Without | With | The board |
| --- | --- | --- | --- |
| RayStorm, frames missed in 25 busy seconds | 99 | 115 | 116 |
| G-Darius, frames missed more than before in 27 seconds | 0 | 18 | 17 |
| G-Darius' load, frames longer than before | 0 | 6 | 9, give or take 1 |

The other games with footage still agree. Each game's first 5,000 frames were run both ways, so a shift between the two is a shift against the film:

| | The change moves it by | Against its film |
| --- | --- | --- |
| Tekken 3 (with three clocks, as first made) | 43 frames before the opening, none within it | the opening keeps the board's pace, as before |
| Soulcalibur | 23 frames, the same from frame 1440 on | not counted again; no drift can have come in |
| Tekken Tag Tournament, Fighting Layer | the same pace as before | counted again: as before (Fighting Layer's title still loads some 58 frames too fast) |
| Street Fighter EX Plus | | counted again: in step |
| Rival Schools | see "At 50 MHz" | |
| Psyvariar: Revision | see "At 50 MHz" | |

- None of the console's 873 times has a load behind a store to another page, so they neither show it nor speak against it: all 44
  programs give what they did.
- Tried and refused: a clock more for every load (that load is right, but RayStorm misses 150, and EX Plus stops at its first screen); two more
  for a load from another page than the last (RayStorm 126, and the console's times say no); a longer refresh (it is 2 frames in that load);
  the same three clocks for a line of the cache (RayStorm 124, and the console's times say no).
- **Not explained**: the 3 frames left in that load, and the 5 and 6 above. The BIOS sets the RAM up otherwise than a console's does (1F801060: a
  console 0B88, a ZN-1 0CB4, the 50 MHz boards 433E or 4F3E); what those bits do to its speed is not published.
- EX Plus has a race of its own at the end of its first screen: it changes to another thread with interrupts on, and if a DMA it has just
  started ends inside those hundred clocks the BIOS never comes back. Here it ends some 180 clocks clear of them.

### At 50 MHz

Those two are ZN-1 games. On the boards whose processor runs at 50 MHz (ZN-2, System 12, G-Net) the three clocks were taken over at first, and then
held against the films of two such boards, with each cost from none to three. Rival Schools' offset from its film (`compare.py`'s pictures, by the film's own
time stamps) should stay the same all the way; Psyvariar: Revision's show should take 5,791 frames.

| Clocks | Rival Schools, frame 2680 | 3640 | 4180 | 5680 | Psyvariar: Revision's show |
| --- | --- | --- | --- | --- | --- |
| none | -300.5 | -304 | -304 | -307 | 5,805 to 5,806 |
| **1** | -300.5 | -302 | -300 | -303 | 5,806 to 5,816 |
| 2 | -301.5 | -299 | -296 | -299 | 5,813 to 5,819 |
| 3 | -301.5 | -298 | -294 | -298 | 5,819 to 5,825 |

So it is 1 there. **This is a figure fitted to Rival Schools' film alone**; why it is less is not known (these boards' BIOS sets the RAM up otherwise, above).
Held against what it was not fitted to, 1 beside 3:

| | 1 beside 3 | |
| --- | --- | --- |
| Psyvariar: Revision's show | closer | 15 to 25 frames too long, not 28 to 34; none would be 14 |
| Fighting Layer's opening, 18 seconds | closer by a frame | too little to count on |
| Tekken 3's opening, 58 seconds | the same | 30 frames sooner there, and 30 all the way through |
| Soulcalibur's show, 53 seconds | the same | 18 sooner, all the way |
| Tekken Tag Tournament, 23 seconds | the same | 30 sooner, and 31 at the very end |
| EX 2's scenes and loads | the same | within a frame with any |
| RayCrisis' "Prepares the start" | **worse** | 13.9 seconds, not 14.4; its board takes 15.95 |

So only Psyvariar really speaks for it, and it would have less still. The System 12 films can't tell: what the clocks change there comes before
the films begin. Films of a start were looked for (27 searches): none of a System 12 was found, and in those of Shikigami (G-Net, below), Strider 2
(rLB0eCE-zzM) and EX 2 Plus (oASsP6-x3IE, both ZN-2) what they show takes the same here with 1 and 3, within 2 frames. EX 2 Plus, filmed by hand from its first notice to
its title, is some 18 frames short here in 1,467, as EX 2 is.

## System 12 beside footage of a real board

Tekken 3's opening, captured from its owner's own System 12 (youtube.com/watch?v=gS2ozrukDP8, 30 frames a second), against ours from
power on, by `tools/reference/zn-video/beside.py`: of our frames, which each of the video's looks most like. From NAMCO PRESENTS to
the title, 59 seconds, 119 moments were looked at: in 100 the two counts are the same 2,167 frames apart within 5, on average 2,167.5 in the
first third and 2,166.4 in the last (a frame of video is two of the board's). The other 19 look more like some other moment of the opening. Nothing was fitted to it. MAME once ran a part of this opening, Paul's throw, well short of the board's speed.

**Soulcalibur's attract show**, from the arcade half of a side-by-side with the Dreamcast's that its maker calls real hardware
(youtube.com/watch?v=Rbb7J34AAfg): from second 9 to second 65 the counts are 1,305 frames apart, 1,306 on average in the first third and 1,303 in the
last, its scenes' loads among them. In a quarter of the moments the likeness is that close; the others are scenes that look alike for long.

    beside.py soulclbr Rbb7J34AAfg.mp4 --from 4 --for 64 --ours 1200:5400 --crop 314:214:12:96 --every 20

**Tekken Tag Tournament's opening film** showed a fault (youtube.com/watch?v=kDdWJfF9m5U). The board shows a new picture every second
frame; ours took three for each. The decoder's speed was Sony's round figure, 9,000 pieces a second. Two things put it right:

- 512 clocks for a block of 8 x 8, so 3,072 for a piece of 16 x 16 in colour, instead of 3,760: measured on five consoles (psx-spx).
  With that alone the light parts kept up and the heavy ones fell behind.
- those clocks counted at the CPU's 50 MHz, not the console's 33.87: the decoder is inside the CPU's chip. This is worked out from the
  film, not measured on a chip. It is how the ZN-2's ROM waits came out as well.

Now the counts are 2,337 frames apart, within 5 at most moments, from second 17 to second 36: the film, the title and the first
seconds of the demo fight. (In its first two seconds the video drifts by about ten frames against ours. Why is not known.)

    beside.py tektagt kDdWJfF9m5U.mp4 --from 15 --for 29 --ours 3050:4700 --crop 682:456:94:18 --every 15

**Fighting Layer's opening** (DArPMXcRRTA, the same channel): from second 36 to 52 the counts are 1,041 to 1,036 apart. What follows, counted by its
scenes over two rounds of the board's show: the opening 694 frames there and here, the load before the title 62 and 64 (here 64), the title 684 and 686 (680),
the load after it 52 and 50 (54). (An earlier count had the title 58 frames early here. It was wrong: a likeness of dark pictures.) The fights are chosen
at random and cannot be compared.

    beside.py fgtlayer DArPMXcRRTA.mp4 --from 8 --for 64 --ours 700:5600 --crop 480:360:84:0 --every 20

**Ehrgeiz** (G8_9Ii1xVyM, the same channel) is the Japanese version there and the world one here: another show, but for its rankings. Those
are in step for their 8 seconds, within 3 frames but for a few moments.

After the change to the drawing's time (above) the three older comparisons were made again: Tekken 3 slips 3 frames in its 59 seconds (it was 1),
Soulcalibur 2.5 in 56 (it was 3), Tekken Tag 2.4 in 19.

The films of Bloody Roar 2, G-Darius and RayStorm get the first of the two only: on the ZN-1 both clocks are the console's. Bloody Roar 2's
has not been held against a board's (no capture was found); the other two were not looked for.

Not compared: the time from power on to NAMCO PRESENTS (the video begins there), the demo fights (chosen at random, and fought to
other settings) and loads in play.

System 12's clock runs on by a battery. In play it is started at the player's own date; every test starts it on 1 June 1997. Tekken 3 counts
the days it has been switched on and opens eight of its eighteen characters by them, from day 34 to day 105; the option
"Every character" opens them at once. Tekken Tag Tournament and Soulcalibur keep such calendars too, and have the same option (Soulcalibur's
also opens the third costumes and the later stages). Online the host's clock and choice are the match's.

## System 11 beside its MiSTer core and footage

System 11 has the PlayStation's first graphics chip, whose commands for the drawing page and the area are laid out otherwise
(`Gpu::SetOld`). MiSTer has a core of the board (github.com/misteraddons/SYSTEM11_MiSTer, built on Robert Peip's PlayStation core), with that chip in it: its VHDL was simulated with the
board's 2 MB and given the commands of six frames, 760 and 1700 of each game (`tools/reference/zn-gpu`: `build.sh old`, then
`KIND=old one.sh NAME LOG VRAM`). Five are the same to the pixel. In the sixth, Tekken's
1700, 2,550 of the 33,570 pixels drawn are not: the core never dithers, though the game asks for it there by the bit that Sony's own
library sets on this chip. With that bit taken out of the logged commands that frame is the same too. Here it is dithered.

Against video of real boards (`beside.py`: the frame of ours that each frame of the video is most like, and by how much the two
drift):

| Game | What | How long | Drift |
|---|---|---|---|
| Soul Edge (youtube.com/watch?v=_oXDD82NtbY) | the opening | 14 s | 2 frames either way |
| | the rankings | 5 s | 2 frames either way |
| | the same show's next round | 10 s | 6 frames in all |
| Tekken, version B (youtube.com/watch?v=akOyAW4w2c8) | Kazuya's film | 9 s | 6 frames in all |

A video begins anywhere, so this says that a second lasts as long, not when the board's first picture comes.

**How long the older chip takes to draw** (2026-12-28, board timing 8). Tekken gives the chip a whole frame for a picture, and at each
vertical blank stops it, done or not. With the later chip's times it was stopped too soon in 17 to 20 of 100 frames of play, and
the end of the list was missing: the life bars, an arm, a leg. A film of a real board (akOyAW4w2c8, eight stages) never lacks them:
of its 17,300 frames with life bars before and after, the bars were gone in none (the two places counted were a cut to the replay
and the staff roll). Now the older chip has times of its own:

- Those that psx-spx ("GPU Rendering Timings") measured on the consoles' older chip, also with video memory of two ports. A shape is
  worked out while the one before is drawn, and a texture's clear pixels cost less.
- The cache's place for a piece of a woven texture is taken from where the program asked for it, not from where weaving put it. By
  the latter, 16 lines of a texture next to each other share 4 places and push each other out, and weaving would only slow the chip.
  This is inferred. MiSTer's core takes the latter, as its unwoven textures do; its notes speak of the pictures only.
- A piece takes 8 clocks to fetch, as in theory, not the 10 or 11 of that console, which the notes put down to its memory's refresh.

Frames in 20,000 of play in which the chip was stopped while drawing: 6,833 with the published times alone, 1,226 with the cache's
places, 539 with the clear pixels, 90 with the 8 clocks, of which 34 had too much to draw (at most 3 % too much, in the dust of a
fall) and the others were changes of scene. Tekken 2 and Soul Edge were stopped 5 and 3 times before and after.

**The C76** has a program of its own inside, which the player's set holds. Its instructions take what Mitsubishi's software manual
(MELPS 7700, 1989) says, with the queue of three bytes its bus unit reads ahead; its timers, converter and interrupts are after the
M37702's user's manual (1991). What rings it was read out of the two programs, not taken from an emulator: the vertical blank at
its first pin, from which it times the half of a frame itself, and the PlayStation's processor at its third. Its sound has nothing
independent to be held against yet: MiSTer's core has that half too, and it was not compared.

## The G-Net beside footage of real boards

There is no FPGA core of the board, so its speed comes from two videos. A camera on a real board's monitor (youtube.com/watch?v=mYIJSpaTh_s,
30 pictures a second) shows RayCrisis' card being copied in, the start and the opening; a direct recording (2tj5OfSwtEQ)
has Psyvariar: Revision's show three times over. Seconds:

| RayCrisis | Board | Here |
|---|---|---|
| The card copied into the flashes ("Loading now") | 119.2 | 118.9, erasing a block taking 0.64 s (fitted) |
| "Prepares the start" | 15.95 | 13.9 |
| Black, to the notice | 4.74 | 3.1 |
| The notice | 2.00 | 2.00 |
| From there to the end of the opening's first scene | 3.84 | 3.84 (fitted) |
| Its next five scenes | 4.07, 5.04, 3.77, 4.04, 4.80 | 4.06, 5.05, 3.78, 4.05, 4.80 |

| Psyvariar: Revision | Board | Here, a card that takes no time | Here |
|---|---|---|---|
| The show, once around | 96.80 | 95.8 | 96.6 to 96.7 when this was fitted; 97.1 to 97.2 now |

- The show was 5,780 to 5,786 frames when the card's speed was fitted. The drawing at the chip's own 50 MHz, fitted to EX 2 (above), made it 5,805,
  and the RAM's page ("At 50 MHz", above) up to 11 more. The card can't be fitted again to take that back: what a command costs is a quarter of a second
  of the show in all, and what a sector costs is held by RayCrisis' load. **Not explained.**
- **The card is written to as well** (2026-12-27). It is a FAT disk, and in seven of the eight G-Net games (all but Chaos Heat) it has a SAVEDATA folder: settings,
  high scores, and Psyvariar: Revision's replays. Until then a write was refused, and Revision waited for ever after a game's name entry. The sectors
  written are kept over the card's own (`GNetCard::written`), in `card.bin` beside the saves, in states, and sent with the host's board
  online. How long a write takes is not known: here as long as a sector read. `boards/zn/checks/card.cpp`.
- **The card** takes 0.25 ms over a command and 0.235 ms over each sector more (2 MB a second). Those two are the one answer that fits both games:
  RayCrisis' load has 2,399 sectors in 171 commands, Revision's show 3,469 in 1,014.
- **A third film, from power on**: Shikigami no Shiro on its board, recorded straight from it at 30 frames a second (youtube.com/watch?v=V2F-Mld4ONc).
  In frames of the board's, to 2 either way:

  | | Board | Here |
  |---|---|---|
  | The G-NET logo | 152 | 153 |
  | "Prepares the start" | 144 | 142 |
  | Black, to the notice | **245** | **193** |
  | The notice | 182 | 180 |

  So the flashes, the processor and the RAM are right in what comes before, and one stage is wrong. In it are two loops that count to 425,000 and
  2.5 million while the sound unit is held (117 of our 193 frames, all in the cache, two loads and a store a turn), and then 62 commands to the card for 2,435 sectors.
  - It is not the card: RayCrisis' next load asks for 2,399 sectors in 147 commands and is right, and at the speed this would want it would be a second too long.
  - It is not RAM set otherwise: the register at 1F801060 is 433E in every G-Net and ZN-2 game, from the BIOS to the end.
  - It may be the loops, at 48 clocks a turn in place of 33. What would make them so is not known. Something that takes the processor's time while the
    sound unit is held (an interrupt we don't raise) would.
  - **RayCrisis' film is in doubt for its start-up.** It has the same two loops, and they would have to be 1.74 times as long there and 1.44 here; and its
    "Prepares" is 15 % off where Shikigami's is right. It was filmed right after the card was copied in, which may have more to do than an ordinary start.
- **Not explained**: the two stages before the notice in RayCrisis' film, which are a tenth and a third too short. Neither waits for the card:
  the first unpacks what is in the flash, and most of the second is two loops that count to 425,000 and 2.5 million while the sound unit is held, 33 clocks a turn.
  Slower RAM would explain the first (see EX 2, above) and not the second. How the flash is read makes no difference
  of that size (tried at 8 and 16 bits, by either clock). Nothing after the notice shows a processor too fast.
- The front end does the first start's copy at once, unseen, and keeps the flashes beside the saves; what is in them is the same byte for byte as
  after a copy at the board's speed (`mare-zn-headless --first yes`).
- A board with another game's settings, or none, writes its own and waits for its watchdog to start it again. That is the
  program's doing. The watchdog's 5 seconds are MAME's number.
- Taito's own manual for Chaos Heat (G2500885A) has the same screens in the same order, and its buttons.

## Beside the whole ZN-1 core

MiSTer's ZN-1 core, processor and all, simulated from its power-up with Sonic Wings Limited's ROMs (`tools/reference/zn-board`): every
access its program makes to a register is logged, and so is ours. Over the first 14 million clocks (0.4 seconds)
the 3,331 accesses are the same, in the same order. Two answers differ: a bit of the serial port's status that the
core holds up by a workaround of its own, and the GPU status's field bit, which is always set in a picture without interlace.

It showed one fault: code run from ROM was too quick by a fifth beside a console's, and was cached a line at a time when the chip
takes a word. That is now as measured. The core still takes about a tenth longer over the BIOS: its wait is fixed at what a
console's settings give (33 clocks an instruction), and a ZN's BIOS sets a shorter one (29).

The simulation runs about 12,000 clocks a second, 50 seconds for a frame, so this is the start-up only. Scenes of play were compared
part by part instead, from logs: the GPU's, the sound unit's and the QSound chip's, above.

**One moment of Fighters' Impact (2026-12-28, `tools/reference/zn-board/moment.sh`).** The same core, begun not at its power-up but with our RAM, scratchpad, processor and DMA registers of the
moment the game starts a drawing list, put there by a small program in the BIOS's place (its cache empty, the sound unit and picture memory blank).
A coin has just been dropped in the attract mode, and the game writes over a packet of that list while the chip is on its way to it ("The games' own
faults, kept"). In clocks from the list's start:

| | Ours | The core |
| --- | --- | --- |
| The packet is written over | 21,950 | 22,537 |
| The chip reads it | about 32,900 | 43,574 |

So the packet is lost on both, by far. The core takes longer over the list than we do; why was not looked into (the console's times above
have lists of up to three empty pieces, 10 clocks each, and ours are the same). Not compared: the picture that follows, and a real board.

## Input lag

Three options (Input latency, all off by default) take frames off a game's own lag. From a press to the first picture that answers it, in
frames, 1 being the picture of the press's own frame; the best is all of a game's options together:

| Game | The board | One frame less | Draw at once | Newest controls | The best |
| --- | --- | --- | --- | --- | --- |
| Bloody Roar | 4 | 3 | 2 | - | 2 |
| Bloody Roar 2 | 3 | 2 | - | - | 2 |
| Brave Blade | 3 | 2 | 1 | - | 1 |
| Chaos Heat | 5-6 | 4-5 | 2-3 | - | 2-3 |
| Dead or Alive ++ | 3 | 2 | - | - | 2 |
| Ehrgeiz | 3 | 2 | - | 2 | 1 |
| Fighters' Impact | 2 | 1 | - | - | 1 |
| Fighting Layer | 5 | 4 | 3 | 3 | 1 |
| Flame Gunner | 5-6 | 4-5 | 2-3 | - | 2-3 |
| G-Darius | 3 | 2-3 | 1-3 | - | 1-3 |
| Night Raid | 3 | 2 | 1 | - | 1 |
| Plasma Sword | 3 | 2-3 | 1-3 | - | 1-3 |
| Psychic Force | 5-7 | 4-6 | 2-4 | - | 2-4 |
| Psyvariar: Medium Unit | 4 | 3 | 2 | - | 2 |
| Psyvariar: Revision | 4 | 3 | 2 | - | 2 |
| RayCrisis | 2-3 | 1-2 | - | - | 1-2 |
| RayStorm | 5-6 | 4-5 | - | - | 4-5 |
| Rival Schools | 2 | 1 | - | - | 1 |
| Shikigami no Shiro | 3 | 2 | 1 | - | 1 |
| Sonic Wings Limited | 4 | 3 | 2 | - | 2 |
| Soul Edge | 6-7 | 5-6 | - | 5-7 | 4-7 |
| Soulcalibur | 4 | 3 | 2 | 3 | 1 |
| Space Invaders Anniversary | 4-6 | 4-5 | 3-4 | - | 3-4 |
| Star Gladiator | 3-4 | 2-3 | - | - | 2-3 |
| Street Fighter EX Plus | 2 | 1 | - | - | 1 |
| Street Fighter EX2 Plus | 2-3 | 1-2 | - | - | 1-2 |
| Strider 2 | 5-6 | 4-5 | 2-3 | - | 2-3 |
| Tech Romancer | 5-6 | 4-5 | 2-3 | - | 2-3 |
| Tekken | 5 | 4 | 3 | 4 | 2 |
| Tekken 2 | 5 | 4 | 3 | 4 | 2 |
| Tekken 3 | 5 | 4 | 3 | 4 | 2 |
| Tekken Tag Tournament | 5 | 4 | 3 | 4 | 2 |
| Tetris: The Grand Master | 3 | 2 | 1 | - | 1 |
| XII Stag | 3 | 2 | 1 | - | 1 |

Measured by `<id>-lag` (`boards/zn/checks/lag.cpp`, 2026-12-28): at 16 moments of play the board is run twice, with a press and without,
for each of seven presses, after 75 frames with nothing held. Where two numbers stand, a press takes one or the other by the moment it comes (a
game that moves every other frame) or by what is pressed; numbers under a fifth of the answers are left out. This is the program and the
board alone: the screen, the pad and the machine come on top. Soul Edge answers most presses only with the next step of a slow movement.

- **One frame less** (`one_frame_less`): a game has a picture finished as a frame ends and puts it on show just after the vertical
  blank begins. The board is run on to there (60 lines at most) and that picture shown: a frame sooner. When the program puts
  none on show, or draws on the one it shows, the board's own picture stays. Rival Schools, Dead or Alive ++, Bloody Roar 2 and Ehrgeiz draw a
  fight on the one 480-line picture they show, so none waits (`Game::onePicture`): there the whole next frame is run. That
  frame is kept as run-ahead's are: while the controls stay as they were it is the game's own next one, and only a change of them costs a second
  frame's work. Not kept: online, with **Early frame** on, with Practice point or Fast forward on, while Record records into a slot or a recording
  is played, or with two or more frames of Run-ahead. Save all recordings, Rewind and the gadgets do not stop it; the input lag readout does
  only in its short looks at the game (up to 20 frames shown or a little more: every 4 seconds of play until five agree, then once a minute).
  Early frame stops run-ahead's frames being kept too, in every game: Rival Schools with One frame less, 70 million instructions a frame of play,
  98 with Early frame. `boards/zn/checks/replays.py` fails when none is kept with run-ahead, or One frame less in these four, and Save all recordings.
- **Draw at once** (`draw_at_once`): run on further, with drawing taking no time, while the program sends the picture after it, and that one
  shown: two frames sooner, three in a game with a picture every other frame. Only where the game sends the whole of a picture in that time
  (`Game::drawsNext`, `drawLines`): 90 lines, 300 in Chaos Heat. Tekken, Fighting Layer, Bloody Roar and Plasma Sword change what
  they sent while it is drawn, so theirs is drawn at the board's pace (`drawLines` -1).
- **Newest controls** (`newest_controls`): on Namco's boards the sound processor reads the controls and hands them to the game a frame late, two
  in Fighting Layer. As a frame begins, that processor's last frames are run again with the newest controls (`Board::controlsLate`), so the
  game has them at once. Unlike the other two it gives the game something else than the board would, so online the host's setting is
  used by both.

The first two touch nothing of the game: after each frame the board is kept, run on out of sight, and put back (`Cabinet::PictureAhead`),
and online each is a player's own setting.

### Proof

**Newest controls** (`boards/zn/checks/newest.sh`): the same play with it off, and with it on and every press that much later, must be the same
game. In Tekken 2, Tekken 3, Tekken Tag, Soul Edge, Soulcalibur, Ehrgeiz and Fighting Layer every picture and every word of RAM is, for
6,000 frames (Tekken Tag's hold only 156 of play). Tekken's program takes some clocks more or less by what is pressed, and a counter of its
own then goes another way: compared in short moments of one play instead (`BRIEF=1`), all 117 are the same, 26 of them answering the press.
All eight were also played online with it on, on both sides and on the joining side alone, and with every frame rolled back: the same
throughout.
Left out: Bloody Roar and Bloody Roar 2 (presses were lost: 124 of 172 moments and 96 of 143 the same), and RayStorm (it sometimes
reads a press in its own frame already). The other games were not tried: their own program reads the controls.

**One frame less and Draw at once** (`tools/check_one_frame_less.sh`): a game is played twice with the same controls, with an option and
without. The board's state must be the same after every frame, and every picture shown must be one the board shows, later or at its own time.
One frame less, in play, on 1,600 pictures a game (2026-12-26, board timing 7; 6 for the ZN-1's and System 11's, which 7 leaves as they were; the
four one-picture games 2026-12-28, on 1,700):

| Game | New pictures | A frame sooner | At their own time | Never shown by the board |
| --- | --- | --- | --- | --- |
| Bloody Roar | 1,600 | 1,600 | 0 | 0 |
| Brave Blade | 490 | 490 | 0 | 0 |
| Chaos Heat | 800 | 800 | 0 | 0 |
| Fighters' Impact | 1,495 | 1,495 | 0 | 0 |
| Fighting Layer | 1,595 | 1,594 | 0 | 1 |
| Flame Gunner | 800 | 800 | 0 | 0 |
| G-Darius | 1,568 | 1,078 | 490 | 0 |
| Night Raid | 1,590 | 1,590 | 0 | 0 |
| Plasma Sword | 1,592 | 1,506 | 86 | 0 |
| Psychic Force | 800 | 800 | 0 | 0 |
| Psyvariar: Medium Unit | 1,580 | 1,491 | 89 | 0 |
| Psyvariar: Revision | 1,190 | 1,190 | 0 | 0 |
| RayCrisis | 1,539 | 1,340 | 199 | 0 |
| RayStorm | 1,600 | 1,600 | 0 | 0 |
| Shikigami no Shiro | 841 | 841 | 0 | 0 |
| Sonic Wings Limited | 1,599 | 1,599 | 0 | 0 |
| Soul Edge | 759 | 623 | 136 | 0 |
| Soulcalibur | 1,596 | 1,596 | 0 | 0 |
| Space Invaders Anniversary | 924 | 454 | 470 | 0 |
| Star Gladiator | 800 | 800 | 0 | 0 |
| Street Fighter EX Plus | 1,597 | 1,597 | 0 | 0 |
| Street Fighter EX2 Plus | 1,573 | 1,573 | 0 | 0 |
| Strider 2 | 800 | 800 | 0 | 0 |
| Tech Romancer | 798 | 798 | 0 | 0 |
| Tekken | 1,600 | 1,600 | 0 | 0 |
| Tekken 2 | 1,598 | 1,598 | 0 | 0 |
| Tekken 3 | 1,597 | 1,597 | 0 | 0 |
| Tekken Tag Tournament | 1,516 | 1,516 | 0 | 0 |
| Tetris: The Grand Master | 1,600 | 1,600 | 0 | 0 |
| XII Stag | 1,599 | 1,599 | 0 | 0 |
| Bloody Roar 2 | 1,397 | 1,397 | 0 | 0 |
| Dead or Alive ++ | 1,482 | 1,481 | 0 | 1 |
| Ehrgeiz | 1,300 | 1,300 | 0 | 0 |
| Rival Schools | 950 | 950 | 0 | 0 |

Draw at once (2026-12-28, 1,699 pictures a game):

| Game | New pictures | Two frames sooner | Three | Less soon | Never shown by the board |
| --- | --- | --- | --- | --- | --- |
| Bloody Roar | 1,551 | 1,515 | 0 | 36 | 0 |
| Brave Blade | 1,699 | 1,699 | 0 | 0 | 0 |
| Chaos Heat | 1,482 | 6 | 736 | 741 | 4 |
| Fighting Layer | 1,594 | 1,589 | 0 | 5 | 0 |
| Flame Gunner | 1,394 | 7 | 696 | 697 | 0 |
| G-Darius | - | 2,361 | 0 | 1,135 | 0 |
| Night Raid | 1,699 | 1,699 | 0 | 0 | 0 |
| Plasma Sword | 1,690 | 1,646 | 0 | 44 | 0 |
| Psychic Force | 1,414 | 12 | 700 | 712 | 5 |
| Psyvariar: Medium Unit | 1,699 | 1,699 | 0 | 0 | 0 |
| Psyvariar: Revision | 1,610 | 1,591 | 0 | 19 | 0 |
| Shikigami no Shiro | 1,676 | 1,676 | 0 | 0 | 0 |
| Sonic Wings Limited | 1,643 | 1,630 | 5 | 7 | 1 |
| Soulcalibur | 1,571 | 1,558 | 2 | 2 | 9 |
| Space Invaders Anniversary | 80 | 3 | 36 | 40 | 1 |
| Strider 2 | 1,632 | 5 | 793 | 837 | 1 |
| Tech Romancer | 716 | 15 | 356 | 358 | 3 |
| Tekken | 1,566 | 1,566 | 0 | 0 | 0 |
| Tekken 2 | 1,661 | 1,657 | 2 | 2 | 0 |
| Tekken 3 | 1,669 | 1,619 | 25 | 25 | 0 |
| Tekken Tag Tournament | 1,699 | 1,699 | 0 | 0 | 0 |
| Tetris: The Grand Master | 1,699 | 1,699 | 0 | 0 | 0 |
| XII Stag | 1,566 | 1,566 | 0 | 0 | 0 |

- G-Darius counted on 3,496 pictures, with Start pressed later than the check does, which never gets it past its title.
- In a game with a picture every other frame, each comes three frames sooner and then stands: that second time is counted "less soon".
- The pictures never shown by the board were looked at, each beside the board's next three: all are whole pictures. They fall in fades to
  and from black and at changes of screen, and in Soulcalibur in one hit's flash, where the board, busier, goes from one picture past the
  next. Dead or Alive ++'s is one picture as the screen goes black.
- Not offered, for they showed pictures the board never does or came no sooner than One frame less: Star Gladiator, Soul Edge, Fighters'
  Impact, RayCrisis, RayStorm, Street Fighter EX Plus and EX2 Plus, and the four one-picture games.
- What it costs in processor time on the Steam Machine (2026-12-28): the whole port's work a frame **while a fight is on**, in ms, without a
  window and with the picture drawn by the processor. First the median, then what one frame in twenty reaches, then how many frames in
  a thousand took longer than the board's (about 16.7 ms). Two runs of each, 1,889 to 4,253 frames of fights in a run; their medians agreed to 0.1 ms.
  `MARE_FRAME_LOG` says at the end of each line whether a fight is on.

| Game | No option | One frame less | Draw at once | Newest controls + Draw at once |
|---|---|---|---|---|
| Tekken | 7.3 / 9.4 / 0 | 9.2 / 9.8 / 2 | 12.4 / 13.1 / 2 | 13.0 / 13.5 / 3 |
| Tekken 3 | 9.2 / 9.4 / 1 | 11.1 / 11.6 / 1 | 13.8 / 14.4 / 10 | 14.1 / 14.9 / 13 |
| Fighting Layer | 8.7 / 9.6 / 1 | 10.4 / 11.3 / 1 | 14.8 / 16.2 / 24 | 15.6 / 17.0 / **59** |
| Soulcalibur | 8.8 / 9.3 / 1 | 11.3 / 11.9 / 1 | 13.2 / 14.0 / 5 | 13.2 / 14.1 / 1 |
| Soul Edge | 10.2 / 10.9 / 2 | 12.5 / 13.4 / 1 | | |
| Ehrgeiz | 11.2 / 12.0 / 0 | 12.1 / 16.7 / **50** | | |
| Bloody Roar 2 | 9.0 / 9.5 / 0 | 10.0 / 11.2 / 1 | | |
| Dead or Alive ++ | 8.2 / 8.5 / 0 | 9.0 / 9.5 / 0 | | |
| Rival Schools | 9.5 / 10.9 / 0 | 10.4 / 12.1 / 2 | | |

- The four one-picture games (Ehrgeiz, Bloody Roar 2, Dead or Alive ++, Rival Schools) are of 2026-12-29, one run of 2,103 to 3,882 frames of fights at the game's own
  speed, with their frame kept. Run again for every picture, as it was before, it took Ehrgeiz 19.6 ms (every frame late), Rival Schools 16.4 (a third
  late), Bloody Roar 2 15.5 and Dead or Alive ++ 13.8.
- Those figures are with Early frame off. With it on no frame is kept, and One frame less costs in these four what it did before.
- **What is left is the frames where the controls change**: 6 in a hundred with this made-up hand, more with a busy player. They are run again in the wait
  before the next frame where there is time. In Ehrgeiz there isn't always: one frame in twenty is late, so its option still says it needs a
  fast computer. Rival Schools' and Bloody Roar 2's no longer do.
- Translating what the interpreter still did in single steps made none of them slower (no option, before and after: Tekken 3 9.2 and 9.2, Fighting Layer
  8.6 and 8.7, Ehrgeiz 11.4 and 11.3).
- **What the player chose is never changed for them**, also where the machine can't keep up (the maintainer's decision, 2026-12-29). Only run-ahead's
  Auto adapts.
- **The lag readout's looks** (Run-ahead runs them too) go in the spare time after a picture. In a frame's own time they made it late: Soulcalibur with Draw at
  once, the same presses, 3,400 frames in play on an M4 (busy; processor time): 121 frames over 1.6 times the median with the readout,
  32 without; the longest 36.0 ms and 21.4. After eight looks that don't agree there are no more, and the readout says ABOUT.
- These are without a window. Every game in one, at 4x: the next section.
- With hit boxes shown, a picture comes no sooner than its boxes are known, and they are drawn as much newer as it is.

### Every game in a window, at 4x

On the Steam Machine, 2026-12-30: 3,600 frames of play a game and way, from the same moment with the same presses, at the game's own speed, in a
1920 x 1080 window nobody sees, sound off (`boards/zn/checks/smooth.py`). The port's own work a frame in ms, the median, then **how many of the 3,600
took longer than the board's** (about 16.7 ms); 36 and more, one in a hundred, in bold. Each game with those of the options it has:

- **No option**: none, at the game's own resolution. **One frame less**: with Newest controls, at 4x. **And Run-ahead 1**: that and Run-ahead 1, at 4x.
  **And Draw at once**: all four, at 4x.

| Game | No option | One frame less | And Run-ahead 1 | And Draw at once |
| --- | --- | --- | --- | --- |
| Bloody Roar | 3.3 / 0 | 5.5 / 0 | 6.6 / 0 | 12.0 / **130** |
| Bloody Roar 2 | 4.7 / 0 | 7.4 / 6 | 7.4 / **450** | 7.4 / **450** |
| Brave Blade | 3.3 / 0 | 5.4 / 0 | 6.5 / 0 | 8.8 / 4 |
| Chaos Heat | 3.0 / 0 | 5.9 / 1 | 8.5 / 0 | 10.0 / **78** |
| Dead or Alive ++ | 4.2 / 0 | 6.6 / 0 | 6.6 / **377** | 6.6 / **358** |
| Ehrgeiz | 6.7 / 0 | 9.7 / **170** | 9.8 / **436** | 9.8 / **436** |
| Fighters' Impact | 4.6 / 0 | 6.6 / 0 | 7.7 / 1 | 7.8 / 1 |
| Fighting Layer | 4.2 / 0 | 7.1 / 0 | 8.1 / 4 | 15.1 / **582** |
| Flame Gunner | 2.3 / 0 | 3.7 / 0 | 5.0 / 0 | 5.3 / 0 |
| G-Darius | 4.3 / 0 | 6.5 / 0 | 7.6 / 1 | 8.8 / 5 |
| Night Raid | 4.7 / 0 | 6.6 / 0 | 7.7 / 1 | 10.6 / **80** |
| Plasma Sword | 4.5 / 0 | 6.6 / 0 | 7.6 / 1 | 14.9 / **714** |
| Psychic Force | 3.3 / 0 | 5.1 / 0 | 6.2 / 0 | 7.0 / 0 |
| Psyvariar: Medium Unit | 5.1 / 0 | 7.3 / 0 | 8.4 / **51** | 10.9 / **185** |
| Psyvariar: Revision | 4.6 / 0 | 6.9 / 0 | 7.9 / 2 | 10.6 / **103** |
| RayCrisis | 5.0 / 0 | 7.3 / 0 | 8.4 / 21 | 8.4 / 25 |
| RayStorm | 4.2 / 0 | 6.8 / 0 | 7.9 / 3 | 7.8 / 3 |
| Rival Schools | 5.5 / 0 | 8.1 / 13 | 8.2 / **436** | 8.1 / **434** |
| Shikigami no Shiro | 5.2 / 0 | 7.5 / 0 | 8.6 / 3 | 11.5 / **186** |
| Sonic Wings Limited | 2.4 / 0 | 4.3 / 0 | 5.3 / 0 | 7.9 / 0 |
| Soul Edge | 4.4 / 0 | 7.0 / 0 | 8.5 / 1 | 8.6 / 8 |
| Soulcalibur | 4.5 / 0 | 7.7 / 0 | 8.7 / 3 | 11.5 / **159** |
| Space Invaders Anniversary | 2.6 / 0 | 4.3 / 0 | 5.4 / 0 | 5.8 / 0 |
| Star Gladiator | 3.0 / 0 | 5.4 / 0 | 6.8 / 0 | 6.8 / 0 |
| Street Fighter EX Plus | 3.4 / 0 | 5.4 / 0 | 6.4 / 0 | 6.4 / 0 |
| Street Fighter EX2 Plus | 3.9 / 0 | 5.9 / 0 | 6.9 / 0 | 6.9 / 0 |
| Strider 2 | 3.2 / 0 | 4.8 / 0 | 5.8 / 0 | 6.4 / 0 |
| Tech Romancer | 4.5 / 0 | 6.5 / 0 | 7.7 / 0 | 8.6 / 27 |
| Tekken | 3.2 / 0 | 5.7 / 0 | 6.8 / 0 | 11.8 / **89** |
| Tekken 2 | 3.3 / 0 | 5.8 / 0 | 6.8 / 0 | 9.0 / 2 |
| Tekken 3 | 4.8 / 0 | 7.5 / 0 | 8.5 / 7 | 12.0 / **247** |
| Tekken Tag Tournament | 4.8 / 0 | 7.5 / 0 | 8.5 / 2 | 12.1 / **213** |
| Tetris: The Grand Master | 3.6 / 0 | 5.0 / 0 | 6.1 / 0 | 7.5 / 0 |
| XII Stag | 4.4 / 0 | 6.5 / 0 | 7.6 / 1 | 9.9 / **37** |

- Without an option no game has a late frame, and with One frame less and Newest controls at 4x only Ehrgeiz has more than 13.
- **Known limit: Run-ahead at 4x in the four one-picture games** (Ehrgeiz, Bloody Roar 2, Rival Schools, Dead or Alive ++). A change of the controls
  costs three of the board's frames there, and that doesn't fit into one. It is left so.
- Those figures are of build 29744eba. Since 936f5783 the frames ahead are run again as soon as the controls change, in the wait before the next
  frame. Timed again in two games, late frames with One frame less, then with Run-ahead 1 too: Ehrgeiz 170 to 167 and 436 to 424, Bloody Roar 2 6 to 1
  and 450 to 218. The others were not timed again.
- **State checks on the Mac, December 30.** Across all 34 games, the state logs matched for 1,800 frames with Run-ahead 1 and
  again with Run-ahead 2. Each check compared three runs at game speed with the same inputs. The first disabled early execution,
  the second allowed it, and the third waited until the last millisecond to force late work. The checks requested 2x resolution,
  One frame less and Newest controls, plus Draw at once and Rewind for Run-ahead 2. The 4x timings above were measured separately.
- Rewind and the input lag readout on as well, in three games, all four options at 4x: Ehrgeiz 436 late, Soulcalibur 173, Tekken Tag
  Tournament 240. (Without them 436, 159 and 213.)
- Not timed: a RetroArch shader on top of 4x, and the Steam Deck.

## The larger picture on a thread of its own

At 2x to 4x on the graphics card, a copy of the chip follows the board on another thread and builds the list the card draws
(`SharpFollower`, boards/zn/sharp.h). It never touches the board. `MARE_SHARP_INLINE=1` is the way without the thread, and the software
renderer always uses that way.

- `checks/<id>-follow` plays three boards in step: with the thread, without it, and the plain board. It compares the lists word for word, the
  board's picture, its state and its sound, with One frame less, Draw at once, Run-ahead kept and thrown away, fast forward, states put
  back and the size changed. 2,100 frames of each of the 34 games: all the same (2026-12-30). Built with `-fsanitize=thread` it is the thread check.
- After more than four frames nobody saw (fast forward, a jump in the replay viewer) both ways start again from a recent frame, not the
  same one, so that one picture's list may differ. Those are counted, not compared; the pictures after them are the same.
- `boards/zn/checks/changes.sh`: settings changed every 40 frames while a game plays, states saved and loaded, and the game closed at 12
  moments. `boards/zn/checks/online.sh` with `CARD=1`: a match between two copies, 4x on both sides or on one.
- Open: in Ehrgeiz a state saved by a script during play can land one frame earlier or later from run to run, with the thread and without it. The
  state itself is a right one. Why is not known yet.

## Not exact yet

- **System 11**: the C76's sound was not held against the core's, nor heard beside a real board. Its serial ports are not there.
- **System 12**: a serial port for tests is not there, and what a real board's empty socket reads as is not known; the start-up
  waits for it, so its length may not be the board's. The H8's watchdog, refresh and DMA are not made (Tekken 3 uses none).

- **RayStorm and G-Darius** are 5 and 6 frames from their boards after 40 seconds of their openings (above).
- **Two loads** of EX 2's show are some 10 frames shorter than the board's.
- **FX-1A**: its YM2610B is Aaron Giles' ymfm, not held against a chip here, nor heard beside a real board.
- **System 12's H8** is held until the PlayStation's program lets it go, which Fighting Layer needs. That game's start-up
  also lets the board's watchdog reset it once; the 4 seconds that takes here are a guess.
- **Drawing time** follows a real console's log (JaCzekanski's ps1-tests, gpu/bandwidth: ten kinds of full screen, all within
  2 %: `tools/reference/zn-gpu/times.cpp`). Which console it was isn't said. Not in the log, so estimates: setting up a
  polygon, shaded pixels, lines, and the texture cache's cost, one rule fitted to two of the ten. MiSTer's core can't settle
  these: it draws as fast as its own memory lets it. The ZN-2's are fitted to footage (above), and two of its loads are still short.
- **Interlaced pictures** (Rival Schools, Dead or Alive ++, Bloody Roar 2, 512 x 480): the chip draws only the lines not on
  screen, half a picture each frame. The time is counted so; the picture is drawn whole.
- **The start-up is later than in MAME**, by the time it takes to read the ROMs, which MAME leaves out ("Wait states are not
  emulated", its CPU's source says). Sonic Wings Limited's opening comes at frame 815, in MAME at 405, and here with those waits
  taken out at 430; Street Fighter EX Plus's attract show then keeps 25 frames behind MAME's all the way. The waits are a console's
  rule at the speeds the BIOS and the game set. No real ZN-1's start-up has been timed against them.
- How loud the PlayStation's sound is beside the maker's (0.35 to 1) is MAME's number, not a measurement; but for Taito's Zoom boards, where it
  goes by recordings of three boards (FX-1B 1 to 1, G-Net 1.5 to 1: [ACCURACY.md](ACCURACY.md)).
  Boards with no sound half are played at 0.35 too, so that the games are alike. G-Darius's effects are quieter than in MAME
  0.289, which leaves out the sound unit's master volume (the game sets a quarter); MAME's later source has it, as here.
- Which steps the noise's rate takes (1, 1.25, 1.5, 1.75 in psx-spx; 1, 1.4, 1.67, 1.86 in the cores) is not settled. No game
  logged plays noise.
- Two of the sound chips have nothing independent to be held against: Taito's (the core's were written from MAME, as ours were)
  and the YMF271 (no core).
- The movie decoder takes all it is given at once and answers in the time that much takes; read by the CPU (no game here does)
  its blocks would come in the wrong order. Bloody Roar 2's movie shows each frame arriving in strips, as its program draws it.
- Taito's effects chip runs its whole program at each sample's start; which of a sample's clocks a new coefficient lands on is
  lost. The ZSG-2's filters are MAME's guesses.
- RayStorm on a board with a blank EEPROM writes its settings and then waits in its test menu. Such a board is started again
  once, at frame 1200 (`new_restart`), as an operator would.
- Start's "Straight to the title" goes to game.cfg's `title_frame`: the first frame past the checks, the warnings and the makers' logos, where the
  game's own show begins (not always the title picture: that can be 30 seconds on). A first start, with the EEPROM as new, is longer in 19 of the games
  (up to 1,396 frames, RayCrisis) and has `title_frame_new`. The EEPROM is kept from there on; Soulcalibur still writes its own then (`eeprom_frame`).
  `boards/zn/checks/title.sh` compares the game with one whose whole boot was shown. The frames hold for `kBoardTiming` 7: a change to it moves them.
- Of the timers' ways to follow the beam only the one the games use is there (the second starts at the vertical blank).
- The picture is one size a game (`screen_width`, `screen_height`), the one it is played in: another mode is stretched to it. That
  loses columns or lines where the other is finer: Flame Gunner's title and choice of player (640 across, 320 in play), Strider 2's title and the
  scenes between stages (512x480, 320x240 in play), a few of G-Darius's screens (640x480). A new game's size must be set from its
  play: until 2026-12-26 eleven games had none, and their pictures were squeezed to 320x240.

## The games' own faults, kept

- **Flame Gunner** crashes at the next Start, to a black screen, if a coin went in during some 15 frames of its title's animation (frames 1484
  to 1498 after power-on; one before or after does no harm). MAME 0.289 does the same with a coin at the same point of the animation
  (its frames 1332 to 1344, tried every fourth), so it is the program's: the game's code is called where another part of it has been loaded. Reset game
  gets out of it. No real board was tried.
- **Fighters' Impact: a coin in the attract mode can spoil the picture.** In MARE 8 of 112 coins tried in the attract mode did (56 moments, held 5 and 6
  frames), and with free play 3 of 56 presses of Start. The coin ends the
  demo's task and begins another on the same stack, where a packet of the drawing list just started still is, and the game does not wait for the list's end.
  The chip follows the overwritten packet to address 0 and takes what is there for drawing commands, a picture upload over its own memory among them.
  The screen is noise for about four seconds, until the game gives the chip up and resets it, and the names, the small clock and the win marks can
  have wrong colours in the fight after it. MiSTer's ZN-1 core, simulated from one such moment, loses the same race ("Beside the whole ZN-1 core").
  **Whether a real board does it is not known**: noise after so many coins is something an arcade would have seen, and no report of it was found,
  so something neither the core nor MARE has right may keep a board from it.
  **Picture noise fix** (the Game page, on in Enhanced) has the chip draw what is on the tasks' stacks as it was when the game started the list
  (`Board::keepsLists`; game.cfg's `stacks`). It takes no clock and writes nothing the program sees. With it on none of those
  224 runs went wrong. In 182 of them nothing had been written over, and each frame was the same as without it, RAM, picture, sound and clock; in the other 28
  that had not gone wrong a few words had been, and the picture (three frames in most) and the timing after it differ. The other 33 games: no such list
  in 528 coins, each with a Start a second later (12 to 24 a game).

## Games

The thirty-four in the README. Not begun: the G-Net's other games (puzzles, mahjong, quizzes); Taito's other FX-1A games, Atari's and the
rest; and the other games on Namco's System 11 and 12.

Adding one: `games/<id>/game.cfg` (copy Sonic Wings Limited's; `file =` is region, offset, size, name:crc), `game.toml`,
`src/features.cpp`, `accuracy.toml` (what it was compared with; `make check` asks for it); a new maker's board is a `Cart` in `boards/zn/zn.h`.

## Training mode

A fighting game's session is `runtime/fight/training.*`, shared: the way to the character choice, the dummy, the readouts,
the frame data. A game's own `features.cpp` gives it a `Description`: where its memory keeps the health, places, what each
player is doing, and so on. Every fighting game here has one. Tekken 3's frame data is read from the moves' own data in the game's memory, and
Tekken Tag Tournament's too: they share `games/tekken3/src/tekken.h`; Tekken and Tekken 2 share
`games/tekken/src/early.h`. What a fighter guards there is copied as each move begins, so the dummy's is written as player 1 attacks.
Tekken's throws cannot be escaped; Tekken 2's can by the two buttons they were made with, and Soul Edge's, all twenty tried, by A and Guard. In Tekken Tag a session's health is each side's fighting partner's, tagging works as in a match, and both partners are filled up again. In
Soulcalibur and Soul Edge a person guards only by holding the button, so the dummy's guard is a change to the game's decision: always, at every height, or never. In Rival Schools, Star Gladiator, Plasma Sword, Tech Romancer,
Fighters' Impact and Dead or Alive ++ the start-over places are close and far instead of the corners (their stages have none, or
none that stay in place). Star Gladiator, Plasma Sword, Tech Romancer, Bloody Roar and Fighters' Impact have no such option as
escaping throws: in the last two every button was tried in the first frames of a throw, and none gets out. In both Bloody Roars
whoever stands still guards by themselves, except low; in a session the dummy guards everything that can be, or nothing, as the
menu says. Outside a session
nothing of the game is read or written, and there is none online.

Fighting Layer is by the makers of the EX games and keeps a fighter as EX 2 does. Its throws are broken as there too: a way and
the second punch or kick, by the third frame after being caught (tried at 0 and 2: no damage; at 5 and 9: too late). In Ehrgeiz whoever stands still guards all but low attacks, and
those only crouching on the fourth button, so its dummy holds that button while a low one comes; the last player to choose a character, the dummy,
chooses the stage, which player 1's controls do for it. In Psychic Force a guard is a button held, and whoever guards cannot turn round: the
dummy waits half a second after Start over. No way out of a throw was found in Psychic Force, with nine
combinations of buttons, so it has no such setting.

**Two draws in Psychic Force end the match**, against the computer: each player is given both rounds, and the game goes on to Continue,
Game Over and "Push 1 or 2 player button". It does not put back the byte that says a round is being fought (127758): 1632C sets it as a match
ends and 16388 clears it, but a draw jumps past that. That is the game's own program, so the board's too. The round is therefore told by
its step as well (1277F8, 1 while it is fought).

**Online sets** need two more facts in the `Description`: `roundsWon`, the rounds a player has won in the game being played, and
`people`, whether both sides are people's. Take them from memory after rounds of either player's, and mind that some games
(Fighting Layer, the Street Fighter EX games, Star Gladiator) put a player's record back for a few frames between rounds, that Soul Edge's own
number of players is 2 only until a loser has come back in, and that Bloody Roar 2 and Tech Romancer never show the last round
as won: there it is whoever is still in (`roundsAlways`). Tech Romancer keeps two damages for each player, one that stays (0x5E100) and one
that heals (0x5E102).

**The check a fighting game must pass**: `make check-dummy GAME=<id>` (`boards/zn/checks/dummy.cpp`; `make check-game` runs it
too). It begins a session, records with player 1's controls on the dummy and replays, and compares press by press and move by
move: three passes, from the same frame, a few frames later, from the other side, after Start over and after a state is loaded.
It also stands still for four seconds (nobody may move by themselves), stands for two minutes (the round may not end) and begins
a session on a board whose EEPROM has been played on. Those found training that let the computer fight for player 2 (Psychic
Force), and one that ran out of time because the clock on the screen is only worked out of the real one (Soulcalibur).
A new fighting game's session is not finished until it passes, and a change to `runtime/fight/` is run over all of them:
`make check-dummy` with no GAME.

**Tekken's sub-bosses.** The board has seventeen fighters in one table and lets a player choose eight. The option "Play as the
sub-bosses" (off unless chosen; online the host's) puts another place in the table as a match is made: the rival of whoever is
chosen with the stick held down, Heihachi with it up. Tekken 2 and Soul Edge, in the versions here, let everyone be chosen.

## Free play

On unless switched off, in every game: Start begins a game with no coin put in. The board's own settings have no free play in most of these games, so the port
uses the coin switch. When Start is pressed with too few credits it presses the switch as a person would, watches the game's credit counter
(`credits` in `game.cfg`) and then presses Start. Nothing in the game's memory is written, and the attract show runs as it does without a coin.
A credit kept in memory was tried first, and seven games did not work with it.
A game that costs more than one credit says so in the same line of `game.cfg`. Online it is the host's setting.

## Custom soundtrack

A player's own music in place of the board's, with the NAOMI games' player (`naomi/port/soundtrack.h`). Capcom's sound board is watched,
never changed (`boards/zn/capcom.h`): the game asks its QSound driver for a sound two bytes at a time, a song's number (00 nn) or FF and a
command (00 everything stops, 05 the music stops), and the ask is kept at the state's end. It is offered where QSound plays only music:
Capcom's driver 2.00 with nothing but music in its song table at 6000 (`CapcomSound::OnlyMusic`, checked at load). While a file plays,
QSound's output is left out of what is heard and plays on unheard, so the state is the same with a soundtrack on or off (`--state-log`,
5,000 frames of attract and a fight). Measured in SF EX Plus: with a file for every song, the board's sound is the PlayStation's alone,
bit for bit, from the first song on; with a file for one song (`song_10`, the checks' fight), the board's own sound until that song starts
and only the PlayStation's after it; `--rollback-test` and run-ahead 1 give the plain run's sound bit for bit.

| Game | Driver | |
|---|---|---|
| Street Fighter EX Plus | Capcom 2.00 | 23 songs, all music (effects and voices on the PlayStation's sound) |
| Star Gladiator | Capcom 2.00 | no: its song table has effects too, and those play on QSound |
| Plasma Sword, Rival Schools, Strider 2 | Capcom 2.10 | not checked |
| Tech Romancer | Capcom 2.11 | not checked |
| SF EX2 Plus, Tetris: The Grand Master | Arika's Q1 driver | no: another driver |

## Practice tools

The other games have `runtime/practice.*`: a game's `features.cpp` says when a person is playing, and gives the tools its
memory allows: where a new game begins, out of harm, ships and bombs that do not run out, full power. "Begin at the stage" runs
a board made anew, unseen, through a coin and Start to the first moment of play. With every tool off nothing is written, and
the attract show is the same with them on or off.

| Game | A new game can begin at | Other tools |
|---|---|---|
| Brave Blade | stages 1 to 7 | out of harm, ships, weapon gauge, power |
| Sonic Wings Limited | stages 1 to 7 | out of harm, planes, bombs, power |
| RayStorm | stages 1 to 8 | out of harm, ships, special attack, power |
| G-Darius | any of the 15 zones | out of harm, ships, capture balls, power |
| Flame Gunner | missions 1 to 24 | out of harm, health, bombs |
| Strider 2 | any mission, any of its first six scenes | out of harm, health, boosts, the clock |
| Tetris: The Grand Master | levels 100 to 900 | the next piece, 20G |
| RayCrisis | stages 1 to 5 | out of harm, ships, special attack, power |
| Psyvariar: Medium Unit | any of its 15 areas | out of harm, ships, bombs, power |
| Psyvariar: Revision | any of its 19 areas | out of harm, ships, bombs, power |
| Shikigami no Shiro | stages 1 to 5 | out of harm, lives, bombs |
| XII Stag | stages 1 to 6 | out of harm, ships, bombs, power |
| Night Raid | stages 1 to 7 | out of harm, ships, bombs |
| Chaos Heat | stages 1 to 7 | life, weapons, the clock |
| Space Invaders Anniversary | rounds 1 to 9 (all that differ) | out of harm, ships |

Hit boxes are drawn over the picture in the shooters below. They are the game's own: each comes from the routine that decides what hits, read
where it reads. The picture is some frames behind the game's memory, so the boxes shown are those of the frame in the picture (measured for
each game by moving the ship and seeing when the picture follows).

| Game | What is shown | The ship is hit in |
|---|---|---|
| Psyvariar, both | ship, bullets, enemies, as circles | a point |
| Sonic Wings Limited | ship, bullets, enemies in the air and on the ground | a rectangle |
| XII Stag | ship, bullets, enemies, its shots | a point |
| Shikigami no Shiro | player, bullets, enemies | a point |
| Night Raid | ship, bullets, enemies, its shots | 4 by 6 pixels; the bullets are points |
| Brave Blade | ship, bullets, enemies | 5 by 5 pixels |
| G-Darius | ship, bullets, enemies as circles, the ground's pieces as boxes | a circle, of 10 units (14 or 18 while it has an arm) |
| RayStorm, RayCrisis | ship, bullets, the enemies as high as the ship flies, its shots | a rectangle in the plane it flies in, some 11 by 10 pixels; the bullets are points |

G-Darius measures in depth too: what is too near or too far to touch the ship has no mark. In RayStorm and RayCrisis lasers have none (they
are lines, tested by code of their own), nor has what RayCrisis tests by its own surfaces: most of the last stage. Space Invaders Anniversary has none to show: a
bomb hits when a pixel of its shape falls on one set in the game's own picture, and only then does its place say what it was (0x26F5C).
That picture is the original game's screen, 256 pixels across, a byte a pixel (the description at 0x8039EDC8): 0x26F5C tests a shape
eight rows deep against it, and is called from two places only (0x22388 and 0x23BB4). Of the translation's 2,786 routines just five use
that screen at all (0x255B8, 0x26E08, 0x26F5C, 0x27710, 0x27EC0), so there is no other test of what hits, no shape apart from what is
drawn, and what is seen is what is tested: a box would only draw the sprite again. (The translation holds the code the recordings ran: a
mode no recording has played is not ruled out this way.)

Of the fighting games, Street Fighter EX Plus and EX2 Plus have them, in a training session: where each fighter can be hit, and what an attack or a projectile hits
with while it can. The game compares spheres hung on the bones, so they are drawn as circles; two that meet in the picture may miss in depth.
A throw is not tested that way and shows nothing.

Rival Schools has them too. It compares upright cylinders, each about a joint: eight for a fighter (one size for the whole character) and up to
two for an attack (0x5EB2C), one or two for a projectile (0x5ECE0), and they are drawn as the boxes those are from the side. In 4,000 frames of
random play the cylinders read this way met in 61 of the 62 frames where the game had an attack of a fighter's hit, and in none where an attack that
still could hit did not. The projectiles' are from the same code, not counted. An attack that has hit cannot again, but its box stays while the hit
holds the fighters still, or one that hits on its first frame would never show.

Plasma Sword's lie any way round, and are drawn so. A fighter is a box on each of ten joints, a weapon in hand one more (0x27593C). An attack is a line on one
joint, the blade or a fist (0x27483C), tried where it is and at three places on the way there from the last step's: the game steps the fighter's
place and the angles down to that joint back by quarters and poses them again (0x274D38). The port does the same sums, so the red fan is what the
blade passed through. In 9,000 frames of random play a line met a box in 96 of the 106 frames the game had a hit, and in 8 of the 663 where it
had none; the sums are not in the game's whole numbers and end up to a few units apart, which may be all of that. Projectiles are upright
cylinders (0x276598), drawn from the same code but not counted. The game tests those against one cylinder about the fighter, not against the
boxes: that one is not shown.

Star Gladiator judges its swings with an earlier version of the same routines, so both games' boxes are one header (`games/plsmaswd/src/sword_boxes.h`).
Here a step is two frames, and the picture shows a pose four frames after it. In 9,000 frames of random play they met in 87 of the 92 hits the
game had, and in 7 of the 425 tests that found none. Only swings: anything it has fly is not drawn yet.

Tech Romancer compares spheres on a machine's joints (0xACA88; some are left out in some states) with attacks of three shapes, all three drawn as
they are: a sphere, a sphere drawn out along a line, an upright cylinder (0xABB24). In 7,000 frames of random play they met in 108 of the 110
hits the game had, and in 1 of the 3,468 tests that found none.

The four Tekkens share one test (0x2337C, 0x175888, 0x1A64C0, 0x115C88; `games/tekken3/src/tekken_boxes.h`). A body is upright cylinders, four in Tekken and Tekken 2 and
fourteen in the others. An attack is up to four lines, from where a fist or foot was a frame ago to where it is, only in the frames it can hit:
often one frame, so the red line is a flash at full speed. Tekken 3 and Tag change the picture's focal length with the stage. In random play the
lines met a cylinder in 31 of Tekken's 32 hits (and in none of the 18 other frames an attack was out), in all 54 of Tekken 2's and 83 of Tag's, and in
Tekken 3 in all but the few the comparison's own frame edge put a frame off. Someone just hit cannot be hit again for some frames, which the boxes do not show. Breath and bolts are drawn from the same code, not seen in a run.

Soulcalibur tests both fighters at once (0x507A4): a body is sixteen parts of one or two balls, and an attack hits with some of those (a fist, a foot) and
with the four corners a weapon's edge swept since the frame before. In random play 72 of the game's 74 hits had them touching, the other two within 28 units
(a body is about 2,000 high), and 4 of 248 other frames of an attack had them touch without a hit.

Soul Edge is Soulcalibur's older kin (0x217C0): balls for the body, and for a weapon or a kicking leg the four corners it swept since the step before. Against
those a ball is tested as the cube around it, so cubes are drawn. In random play they met in 792 of the 825 touches the game counted, and in 8 of 4,852 others.
The red stays while the attack's window lasts, after it has hit too.

Fighting Layer works out balls for each fighter and for each attack before it tests them, and those are what is drawn, a projectile's too. A throw is
marked as one in the same list and shows nothing, and neither fighter has any while it cannot be hit.

Ehrgeiz has up to 23 balls a fighter, weapon included (0x5070C), and an attack is some of the same balls: they turn red while they can hit. They hit
anywhere between their place in the frame before and this one's, and only this frame's is drawn. An attack can hit until it has, so a blow that lands at once is red for
a single frame. Fighting Layer's and Ehrgeiz's were compared with the picture, not counted over random play as the others were.

Psychic Force is the simplest: a circle about each fighter, one or more for each attack, tested in the plane of the fight at the end of each step of two frames
(0xC3CDC). The circles shown are the two lists that test reads, whoever's they are. Checked against the picture, not counted.

Fighters' Impact compares each of a fighter's fifteen joints with each of the other's (0x97DCC), and a move says which of them strike. They touch where the distance
squared is no more than two numbers added, one a joint; the balls drawn are the roots of those, so a touch needs a little more than two balls meeting. The hands
(joints 6 and 9) cannot be hit. In 5,000 frames of random play the sums agreed with the game in all 68 frames with a touch and in all 151 others of an attack.

Dead or Alive ++ tries balls on the parts that strike against a ball, or a ball drawn out from joint to joint, for each part of the other's body (0xE7660);
which parts there are changes with what the body is doing. In 5,000 frames of random play the sums agreed with the game in all 49 of its touches and in all
328 other frames of an attack. The bodies' picture is one frame behind the memory and the camera's two, and the port allows for both.

Bloody Roar and Bloody Roar 2 share a routine (0x331EFC; 0x2EA110): up to eight balls on joints of the one who attacks against a ball on each of 11 to 15
of the other's, all in the CPU's scratch memory, as is the camera. The second game also tries most attacks along the way from the last step's place,
which is drawn as one shape. In 1,500 frames each, the sums agreed with every hit the game gave (20 and 15) and once named one it did not give.

Their training sessions first took a count of plays for "this player is in". The game keeps that count in the EEPROM, so a session began only on a
board that had never been played. Every fighting game has since had a session begun three times over on the same EEPROM.

`tools/probe` is how those places are found: `cmake --build build --target mare-zn-probe`, then `probe.py` from Python runs a
game frame by frame, keeps and restores it, and says what code reads or writes an address.

## What could come next

From a survey of 90 arcade games on PlayStation-based boards against MAME's drivers (2026-12-20, made before any of this
was built; the counts and efforts are its estimates, not checked again). What it called the big jobs are done: the processor,
GTE, GPU and SPU, and the extra sound of Capcom's, Raizing's and Taito's (Zoom) games. That makes these cheaper than it said:

| Group | Games | Still to add |
|---|---|---|
| ZN-1 without extra sound hardware (Gallop Racer 2 and 3, Tondemo Crisis...) | 12, three here | nothing, or another way of banking the ROMs |
| Capcom's ZN-1 and ZN-2 (Star Gladiator, Street Fighter EX and EX2...) | 10, eight here | little |
| Taito with Zoom | 5, three here | little |
| Taito G-Net | 22, eight here | nothing, or the game's own controls |
| Taito with a YM2610B (Magical Date, Super Football Champ...) | 5, one here | little |
| Cool Boarders Arcade Jam, Heaven's Gate | 2 | the YMZ280B |
| Namco System 12 | 13, five here | protection that differs by game |
| Namco System 11 | 7, three here | protection that differs by game |
| Namco System 10 | 9 | NAND storage, decryption set up for each game |
| Konami GV, System 573 | 2 | a board for one game each: poor value |

Order: the ZN games that need little, the G-Net's others, the YM2610B's and the YMZ280B ones, then
the rest of System 12 and 11. Hard cases: Um Jammer Lammy NOW! (a CD audio board), Seishun Quiz Colorful High
School (an MP3 board with a processor of its own), Toukon Retsuden 3 (its picture is wrong in MAME, so nothing to compare
with), Susume! Taisen Puzzle-Dama (runs from a CD that MAME marks as a bad dump).
