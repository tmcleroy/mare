# ST-V: time

The machine spends time as the board does: each CPU has its cache, its pipeline's stalls and its waits for the bus;
DMA and the VDP1's drawing last as long as they should. Games slow down (and load) by these, so they are on
unless the player chooses Slowdown: Off (docs/SLOWDOWN.md).

## Where the figures come from

The FPGA core ([Saturn_MiSTer](https://github.com/MiSTer-devel/Saturn_MiSTer), its ST-V build) runs in Verilator:
`tools/reference/stv/build.sh` builds it from a clone beside this repo; nothing of it is copied here. A program of our own in place
of the BIOS (`tools/reference/stv/timing_rom.py`) runs short stretches of code from the cache, times them with the
CPU's timer and leaves the counts in work RAM. The same program runs here:

    timing_rom.py rom DIR
    sim --dir DIR --frames 48 --watch $(timing_rom.py watch) --log core.txt
    mare-stv-headless --game games/shienryu/game.cfg --roms ROMS --bios DIR/bios.bin --frames 48 --watch $(timing_rom.py watch) > ours.txt
    timing_rom.py compare core.txt ours.txt

What it showed:

- **CPU** (`cpus/sh2/sh2.cpp`): a value loaded is there one cycle late; a memory or multiplier access in the second half
  of a long word delays the next fetch by one, unless a jump comes next or it is in the slot of a branch that leads to the second half of one; a product takes 4 cycles (16 bits: 1), and only reading it waits.
- **Bus**: a read keeps the CPU until it is answered, a cache line until its last word. A write goes on alone. Writes to video and
  sound leave the CPUs' bus after 3 cycles, and the SCU finishes them; the next access on its side waits.
- **The cartridge's waits** (`CartridgeWaits`, `boards/stv/machine.h`): a program tells the SCU how long the cartridge takes (its registers
  B0 and B4). The BIOS sets the longest, 15: 51 cycles a read, 41 a long word by DMA. Shienryu and Radiant Silvergun go down to 3 (26 and 17);
  Groove on Fight and Final Fight Revenge leave the BIOS's. `timing_rom.py rom DIR 1FF0` tests with those; the table below is with 3.
- **Where a Saturn has its CD block** (05800000 on) nothing waits: 10 cycles a read. The BIOS looks there all through "SYSTEM CHECKING".
- **The SMPC's commands** (`tools/reference/stv/smpc_rom.py`, the same way; the core runs the chip's own program): about 1,000 cycles each until
  its busy flag is clear, and the second CPU's first instruction some 580 behind that. The request that Radiant Silvergun and Final Fight Revenge
  send every frame (INTBACK with FF F8 F0) takes 48,184, 1.7 ms; here 48,168. It is answered with the system's status, as FF counts as 01.
- **DMA**: while the SCU copies from or to the work RAM the CPUs' bus is its own for the whole transfer. Any other
  transfer keeps only the SCU's side.
- **VDP1** (`Vdp1Clock`, `boards/stv/vdp.cpp`): so much a command, a line and a dot. Slanting lines have extra dots; a half
  transparent dot costs two and a half. A line shorter than its texture also takes a cycle for every texel passed over: all of them, or
  every other one if the game asks for the high speed shrink (0x1000 of a command's mode). A turned shape's line is over where it leaves
  the screen, but not an exactly diagonal one.
- **Two CPUs, one bus** (`BusBetweenCpus`, `boards/stv/machine.cpp`): the bus is the first CPU's until the second asks. It is
  given up after any read, and after a write unless the next access is there already (up to three writes on end; to the
  SCU's side as many as there are). Each change of hands takes two cycles.
- **Refresh**: each CPU, 5 cycles every 216, in an idle gap while it has the bus or right behind a work RAM access.
- **The CPU's own DMA**: a read and its writes are one unit; units take turns with the CPU's own accesses.
- **Writes to the SCU's side** (`ScuWriting`, `boards/stv/machine.h`): the SCU keeps two of them, so a third waits until the first is over.
- **VDP2 RAM with the picture on** (`VdpUpdateVramTimes`, `VramWait`, `boards/stv/vdp.cpp`): the picture goes first. Each half of the RAM has
  a map of a line's 427 or 455 dots: taken are the fetches of the layers that are on, slots set to "no access" in a divided half (until the
  rotating layer's part of the line is over, on or not), and between two lines the tables, the rotating layers' parameters and the
  refresh. A write is taken at once and put into the RAM in the next dot left; until then the VDP2 answers nothing else.
- **The divider** (`DivideWait`, `cpus/sh2/sh2.cpp`): 41 cycles, 9 when it overflows; whoever asks for its registers earlier waits.

## A whole game

Shienryu against the core, both from power on with the same controls (`--watch 060AE5D0`, the game's frame counter). Its
loading pauses, in frames:

| | core | ours |
|---|---|---|
| counter starts, in frames of time from power on | 1383 | 1387 |
| pauses in play, stage 1 | 22, 23, 108, 5, 5 | 23, 23, 109, 5, 5 |
| pauses in the attract screens | 22, 13, 14, 13 | 23, 13, 14, 13 |

Through stage 1 (3,263 steps of the counter after its first pause) every step but four takes one frame, on the core and here, and the
four are the same: 29, 46, 47 and 7F4 (24, 109, 6 and 6 frames on the core; 24, 110, 6 and 6 here). The work done in a frame, over
groups of 228 frames up to the counter's 84C: first CPU 0.3 % less than the core's to 0.6 % more, second CPU 1.8 % less to 0.8 % more.

Radiant Silvergun, the same way (`--cipher 4` for the core, `--watch 060FFC20,060FFF3C`: its frame counter and its random number, which
steps once in a frame of play): title, the weapons' tutorial, stage 3A until the ship is lost (about 1,000 steps of it, to the counter's 3341),
then the end of the game, the rankings, the title and the story, to 9740. Up to 7740, 9 of its values come with another random number, all of them
where a pause is a frame longer or shorter on one side in the menus; in the stage they are the same without exception. After it: at 3351,
3355, 3360 and 3368 for 2, 3, 8 and 2 frames, at 5206 (3) and 5759 (4), eleven double frames at 5813: the same on both. From 7740 to 9740 no
step differs, in length or in number. Its pauses, in frames:

| | core | ours |
|---|---|---|
| menus and tutorial | 25, 14 | 24, 14 |
| before the stage | 25, 22, 16 | 24, 22, 16 |
| the stage's loading | 38 | 39 |
| in it | 3 | 3 |

The stage's loading took 34 here until the VDP2's RAM, the SCU's two places and the divider were as described above: it copies most of its
data to the VDP2 with the picture on, a rotating layer included. `timing_rom.py rom DIR 1430 REGS` tests with that picture's registers
(`mare-stv-headless --regs FRAME` prints them).

The stage with continues, through its boss and into the next area (27 December 2026, `--by 060FFC20`, the counter's 1841 to 7741, 5,900 frames
on each side): 5,834 steps of the game on the core and 5,831 here, their random numbers the same ones in the same order; of the three missing
here two fell between two frames and one is behind the end of the run. The boss's explosion is where the board itself slows down, to half speed: 294 steps in 400 frames on the core,
292 here. The slowdown begins a frame later here (5001 for 5000), so from there on this game is one frame behind the core's.

Until then ours took 279 steps through that explosion and the two games parted: the VDP1's time did not know the high speed shrink, which nearly every
piece of the explosion uses, and took up to two thirds too long for a small one. Now the lists of that scene, drawn by themselves, take
0.4 % more than on the core to 0.1 % less, and in the game the drawing ends within about 2,000 cycles of the core's in a frame of 478,660.

Final Fight Revenge, without controls (`--cipher 3`, `--watch 06049F78`): its steps at 1283.4, 1334.4, 1358.4, 2151.4 and 2158.4 frames of time on
the core, 1281, 1331, 1355, 2147 and 2154 here.

The BIOS's start-up with Groove on Fight's cartridge, the same way (`--watch 06000824`): its steps at 39.4, 235.4, 1223.4, 1234.4, 1244.4 and
1254.4 frames on the core, 39, 234, 1221, 1231, 1242 and 1251 here. (Count time, not the core's frames: it has no picture for the clock change
and at power on, so its frame numbers fall 10 behind.)

Groove on Fight stops for two frames every 245 to copy a background (06074242: 12,287 half words from the cartridge to low work RAM). A
half word of that loop takes 80.25 cycles on the core and 83 here, so all of it takes 2.06 and 2.13 frames: the stop is the board's.

Two matches with the same controls on both sides, by the game's own count (`--by`; coins, two players, the choice, a fight nobody moves in):

- **Groove on Fight** (`--watch 060CA600,060D1BAC,060C6678,060C6878`): from the choice of characters into the fight 1,932 steps, not one of
  another length: 2, 4 and 3 frames where the round starts, 3 every 243 steps for the background; health and the clock change at the same steps.
  In the menus before it the counter is one step on here, and the loading takes 43 + 71 frames for 44 + 72. One pause is open: 2 frames for
  the core's 9, between the choice of game and that of characters.
- **Final Fight Revenge** (`--watch 06049F78,0605B190`): 1,672 steps, from the first screen to the fight's 85th second; the clock the same at every one,
  the pauses the same or a frame apart (24 for 25, 27 for 28, 22 for 23), 1,782 frames in all for 1,785.

Final Fight Revenge's own slowdown (28 December 2026): two players who press buttons nearly all the time, by the game's own count, Damnd against
El Gado with a barrel, a gun and fire (`--by 06049F78`). In the same 1,031 steps of the fight, 18 seconds, the core loses 42 (a frame goes by with
no step) and this game 44, 38 of them at the same step; the worst second loses 8 on both; the clock changes at the same step every time. The heaviest of
the fights tried, Andore against Andore in the scrapyard, was held against it too, two matches and 42 seconds: in the first the core loses 64
steps and this game 58, 54 of them the same; in the second, the heavier, 62 and 66, and every one of the core's is lost here as well. The worst
seconds lose as many on both (9 and 7), and the clock changes at the same step but for one change a step apart. Over both fights that is 168
steps lost on the core, 168 here, 154 of them the same. So the slowdown is the game's, as far as the core stands for the board: these are two
fights on two stages, a core in simulation, and no real board was measured.

What it runs short of, measured here in that fight: the first CPU waits (0603D082 and 0603CC8C) for 27 % of a frame in most steps, the second
(0604199A) for 29 %. In the frame before a lost step the first has 12 % left: a step a little longer than usual ends too late for its frame, and both CPUs then
wait through most of the next. In six such fights of made-up hands 1.4 to 3.5 steps a second are lost, up to 9 in the worst one; calmer hands
lose 0.6 to 1.0.

The stages of those six fights, all outdoors, with the steps lost a second there, and with 20 % more time for both CPUs in each frame (an
experiment on the branch stv-more-time, 28 December 2026; the game as it is has no such thing):

| Stage | Fighters | Lost a second | With 20 % more |
|---|---|---|---|
| Waste ground before a power station | Sodom, Cody | 2.1 | 0.3 |
| The same | Cody, Cody | 1.7 | 0.2 |
| Street with painted walls | Andore, Edi. E | 1.4 | 0.1 |
| Scrapyard | Andore, Andore | 2.9 (3.5 in the second match) | 0.4 |
| Park by day | Haggar, Haggar | 1.5 | 0.1 |
| Park by night (the fight held against the core) | Damnd, El Gado | 2.4 | 0.2 |

One pair of fighters a stage, so this doesn't tell a slow stage from slow fighters or busy hands. The VDP1 is not what is late: in the
scrapyard and the park by night it was done by line 135 in every lost frame and the one before it. With more time the clock changes at the same steps as
before. No other stage was measured, nor one player against the computer.

Pictures, held against the core's at the same step of the game's counter (`--shot`, 27 December 2026):

| | frames | the same pixel for pixel | the others |
|---|---|---|---|
| Radiant Silvergun, tutorial to stage 3A, then rankings, title and story, three interlaced | 21 | 16 | 1, 44, 49 and 299 pixels of 78,848; one title picture a step of its fade apart |
| Radiant Silvergun, stage 3A with continues, to the boss | 8 | 2 | 11 to 331 pixels, on turned and scaled sprites |
| Radiant Silvergun, the same behind the boss | 7 | 0 | the ship, the shots and the turrets a step apart, as the controls go by the counter and the core slows down a frame earlier |
| Final Fight Revenge, attract mode | 14 | 7 (one of them a frame later) | 144 and 34 pixels, on the fighters' surfaces; 328 to 4,977 while the title's picture is replaced |
| Final Fight Revenge, two players | 8 | 2 (the choice of characters) | 246 to 308 pixels, along the edges of textured surfaces |
| Groove on Fight, two players | 5 | 4 (two of them a frame later) | 425 pixels, where GO! flies in |

Final Fight Revenge's title has black pieces and an old strip in its white flash (2297 to 2301): the board's own. The game stops for four
frames to replace the picture in sight, and the core shows the same, a few lines further on or back.

The choice of characters had NBG2 eight dots too far left: that screen has four character accesses where two are enough, and the first two
come before the pattern name does (`AccessCycle`, `boards/stv/video_regs.cpp`). Put right 27 December 2026; nothing else in the four games changed by it.
What is left on the fighters is which texel a surface shows at its edges. The rule here (`TexelWalk`) is the Saturn emulation community's, from the
console; the core has another. Which is the board's is not known.

The core draws an interlaced picture a field at a time; the field was compared with those lines of ours. Final Fight Revenge's attract mode
fights a match: 1,973 steps of its counter are taken alike, 1 to 8 frames apart in 3,300.

## The core in Verilator: signals between the CPUs

The core puts the line by which one CPU signals the other (a write to 21000000 or 21800000, seen at the other's timer) back up with a blocking
assignment. In an FPGA the other CPU still sees it low at that clock edge; in Verilator it never did, so no such signal arrived, and Radiant
Silvergun, whose second CPU waits for one, stood still after the start-up. `build.sh` puts that right in its own copy. The games compared before
that do not wait for one. (One difference is left: a single byte written to the even address signals here and not on the core. No game does it.)

## The music's tempo

The sound programs of all five games set the SCSP's timer B to 212 and write it again at every interrupt, so a timer that counts one tick more
or less changes the music's tempo by about 2.2 %. Here it interrupts 256 - 212 ticks after the write, as the core's does. The Model 2's
board has the interrupt a tick later (257 - 212, `timersOverflow`). `tools/reference/stv/music.py` looks for our music in a recording at
both tempos:

| Game | Recording | Tempo beside ours | Pitch beside ours | Fit at our tempo / 2.2 % slower |
|---|---|---|---|---|
| Radiant Silvergun | The official soundtrack CD of 1998, Return (original version) | 0.06 to 0.32 % slower, four stretches of 12 to 32 s | the same to 0.01 % | 0.15 to 0.21 / 0.08 to 0.09 |
| Cotton 2 | Saturn version, a capture of 2006, 46 s of the first stage | 0.07 % faster | 0.19 % higher | 0.33 / 0.12 |
| Shienryu | Saturn version, a capture of 2006, 12 s of the first stage | 0.04 % slower | the same to 0.01 % | 0.20 / 0.08 |

So the tick more is not in these games, and `timersOverflow` stays off for the ST-V. (A fit of about 0.1 is what music that does not match gets.)

- None of the three is a recording of an ST-V board. What the CD was recorded from is not known; the captures (Retro Core's Sega Saturn
  Shooting Special, parts 1 and 2) do not say what they were played on, a real Saturn most likely.
- Final Fight Revenge gave no match in Retro Core's volume 24. Groove on Fight was held against a rip of unknown origin only (0.1 to 0.2 %
  slower), which proves nothing.
- The few tenths of a per cent are not explained; they do not go the same way in every game.

## What is not in it

- The core's memories answer at once in the simulator, so the VDP1's figures are without waits for its own RAM.
- The VDP1's time does not know end codes (which cut a texture's line short) or the mesh (5 % less on the core).
- With both CPUs busy some mixes are still off by more than 3 %, writes most of all (the rows marked `*` below).
- Writes to VDP2 RAM with the picture on that follow each other at once are still up to 18 % off in some pictures; the copy loops of a
  game are within 5 %, but for one (long words to the second half, 15 % with Radiant Silvergun's picture).
- A CPU's work RAM reads during its own DMA take longer than on the core in two cases: from the cartridge (about 60 %), and
  from the low RAM while the other CPU reads too (about a third).

## Two things the start-up showed

Groove on Fight began with two credits nobody had paid for; on the core it has none. Two faults of ours, both put right:

- **The clock change** (the SMPC's commands 0E and 0F, which a game gives to go to 352 dots a line). The core holds the SCU and
  the video chips in reset for 406,480 cycles of the SMPC's own 4 MHz (101.6 ms) and then sends the master CPU an NMI. The BIOS has
  put that CPU in standby, so the watchdog timer counts to its end once more before it wakes (2^20 cycles as the BIOS sets it, about
  39 ms). Ours took 7 ms in all. The sound chip is not reset: on this board that is the port's to do. From the sound CPU's start to
  its next stop, all of this between them: 3,812,603 cycles on the core, 3,809,521 here.
- **The board's eight switches**, which the sound CPU reads at 600000 and which are all open: ones. Ours read zeros, and the BIOS
  counts two of the switches as coins.

## The table

Cycles for one pass of a test's unit; for DMA and drawing, cycles from the start until the chip says it is done, the
program's own polling included. `*`: more than 3 % (and 0.3 cycles) apart.

```
                                                          core      ours
nop nop                                                   2.34      2.34
cached read32, nop                                        2.34      2.34
nop, cached read32                                        3.34      3.34
two cached reads                                          3.34      3.34
cached read32, its use, nop nop                           5.34      5.34
nop, cached read32, its use, nop                          5.34      5.34
work RAM read32, nop                                      9.44      9.44
work RAM read32, 9 nops                                  17.92     18.08
work RAM read16, nop                                      9.44      9.47
work RAM line, add                                        9.94      9.97
work RAM line, add, 10 nops                              18.90     18.80
work RAM write32, nop                                     4.34      4.34
work RAM write32, 3 nops                                  4.75      4.75
work RAM write32, 13 nops                                15.38     15.38
work RAM write16, nop                                     4.34      4.38
work RAM cached write32, nop                              4.31      4.38
work RAM write32, read32                                 13.59     13.53
work RAM write32, read32 elsewhere                       13.59     13.56
low RAM read32, nop                                      16.62     16.56
low RAM read32, 9 nops                                   24.92     24.92
low RAM read16, nop                                       9.50      9.50
low RAM line, add                                        59.91     60.69
low RAM line, add, 10 nops                               57.90     58.70
low RAM write32, nop                                     14.12     14.16
low RAM write32, 3 nops                                  14.25     14.31
low RAM write32, 13 nops                                 15.38     15.38
low RAM write16, nop                                      7.19      7.19
low RAM cached write32, nop                              14.12     14.16
low RAM write32, read32                                  31.91     31.78
low RAM write32, read32 elsewhere                        24.66     24.69
ROM read32, nop                                          18.69     18.59
ROM read32, 9 nops                                       27.00     26.92
ROM read16, nop                                          10.53     10.47
ROM line, add                                            68.09     68.81
ROM line, add, 10 nops                                   64.30     65.20
cartridge read32, nop                                    28.41     28.62
cartridge read32, 9 nops                                 36.67     36.92
cartridge read16, nop                                    28.47     28.59
cartridge line, add                                     106.84    108.44
cartridge line, add, 10 nops                            109.10    110.60
VDP1 RAM read16, nop                                     31.25     32.00
VDP1 RAM read32, nop                                     31.19     31.94
VDP1 RAM write16, nop                                    11.06     11.09
VDP1 RAM write32, nop                                    12.06     12.09
VDP1 RAM write16, 13 nops                                15.38     15.38
VDP1 RAM write16, work RAM read32                        14.53     14.56
VDP1 RAM write16, 2 work RAM writes                      11.16     11.53  *
VDP1 picture read16, nop                                 29.19     30.00
VDP1 picture read32, nop                                 29.19     29.94
VDP1 picture write16, nop                                11.06     11.09
VDP1 picture write32, nop                                12.06     12.06
VDP1 picture write16, 13 nops                            15.38     15.38
VDP1 picture write16, work RAM read32                    14.56     14.53
VDP1 picture write16, 2 work RAM writes                  11.16     11.53  *
VDP2 RAM read16, nop                                     41.94     42.06
VDP2 RAM read32, nop                                     41.94     42.06
VDP2 RAM write16, nop                                     5.62      5.16  *
VDP2 RAM write32, nop                                     6.22      6.16
VDP2 RAM write16, 13 nops                                15.38     15.38
VDP2 RAM write16, work RAM read32                        14.53     14.53
VDP2 RAM write16, 2 work RAM writes                      10.62     11.56  *
VDP2 colours read16, nop                                 22.06     21.88
VDP2 colours read32, nop                                 22.06     21.88
VDP2 colours write16, nop                                 5.16      5.16
VDP2 colours write32, nop                                 6.16      6.16
VDP2 colours write16, 13 nops                            15.25     15.38
VDP2 colours write16, work RAM read32                    14.53     14.56
VDP2 colours write16, 2 work RAM writes                  10.66     11.53  *
sound RAM read16, nop                                    49.31     50.12
sound RAM read32, nop                                    49.31     50.12
sound RAM write16, nop                                   19.00     19.00
sound RAM write32, nop                                   33.09     32.84
sound RAM write16, 13 nops                               18.88     19.25
sound RAM write16, work RAM read32                       19.12     19.09
sound RAM write16, 2 work RAM writes                     19.12     19.06
VDP1 register read16, nop                                27.19     27.94
VDP2 register read16, nop                                41.44     42.12
VDP2 register write16, nop                                5.19      5.19
sound register read16, nop                               49.31     50.12
sound register write16, nop                              18.88     19.00
SCU register read32, nop                                  9.50      9.47
SCU register write32, nop                                 4.31      4.31
SMPC read8, nop                                          10.50     10.47
board input read8, nop                                   10.53     10.50
the CD's place read16, nop                               12.59     12.47
the CD's place read32, nop                               12.56     12.47
cartridge write16, nop                                   12.31     12.09
a half word copied as Groove on Fight does               55.25     57.75  *
second cartridge read32, nop                             28.38     28.59
behind the cartridges read32, nop                        28.53     28.62
CPU register read8, nop                                   2.34      2.34
CPU register read32, nop                                  3.38      3.34
CPU register read16, nop                                  3.31      3.34
CPU register write32, nop                                 2.34      2.34
a division, its result                                   12.38     12.38
a division, 9 nops, its result                           14.38     14.38
a division, 47 nops, its result                          56.50     56.50
a division of 32 bits, its result                        46.38     46.38
a division of 64 bits, its result                        46.38     46.38
nop, a division of 32 bits, its result                   46.38     46.38
nop, a division of 64 bits, its result                   46.25     46.38
nop, cached read32, bra, 3 nops                           7.62      7.69
2 nops, bra, 3 nops                                       7.69      7.69
nop, cached read32, bf/s, 3 nops                          8.56      8.56
2 nops, bf/s, 3 nops                                      7.56      7.56
nop, cached read32, bt/s, 3 nops                          7.81      7.81
2 nops, bt/s, 3 nops                                      6.81      6.81
nop, cached read32, bf, 3 nops                            8.56      8.56
2 nops, bf, 3 nops                                        7.56      7.56
nop, cached read32, bt, 3 nops                            7.75      7.81
2 nops, bt, 3 nops                                        6.81      6.81
nop, bra, cached read32, nop                              5.31      5.34
bra, cached read32, 2 nops                                6.31      6.34
bra over a nop, cached read32, nop                        4.31      4.34
nop, cached read32, jump over a nop, nop                  6.62      6.69
bt/s, cached read32, 2 nops                               5.44      5.47
bf/s, cached read32, 2 nops                               6.19      6.22
bt/s over a nop, cached read32, nop                       5.22      5.22
bf/s over a nop, cached read32, nop                       4.47      4.47
nop, work RAM write32, bra, 3 nops                        7.69      7.69
cached read32, bra, 2 nops                                5.34      5.34
nop, cached read32, nop, bra, 2 nops                      8.62      8.69
work RAM write32, cached read32                           4.34      4.41
work RAM write32, nop, cached read32                      4.65      5.10  *
work RAM write32, cached read32, 6 nops                  10.38     10.38
low RAM write32, cached read32                           14.09     14.16
low RAM write32, 3 nops, cached read32                   14.42     14.50
low RAM write32, 2 cached reads, 12 nops                 18.38     18.38
low RAM write32, CPU register read32, 14 nops            21.50     19.38  *
sound RAM write16, cached read32                         19.00     19.03
sound RAM write16, cached read32, 30 nops                35.75     35.75
mul.l, sts macl                                           8.38      8.34
mul.l, 4 nops, sts macl                                   8.75      8.69
mul.l, mul.l                                              5.38      5.34
dmuls.l, sts mach                                         8.38      8.34
muls.w, sts macl                                          4.34      4.34
mac.w twice                                               8.91      8.84
mac.l twice                                               9.88      9.88
bra, nop in its slot                                      3.31      3.34
bra, two nops                                             4.34      4.34
sett, bf not taken                                        2.31      2.34
sett, bt taken over a word                                5.69      5.69
sett, bt taken to an odd word                             8.38      8.38
sett, nop, bt/s taken, nop                                5.69      5.69
tas.b, nop                                               13.56     13.56
or.b #0,@(r0,gbr), nop                                    4.41      4.44
stc.l gbr,@-r1, ldc.l @r1+,gbr                            6.34      6.34
DMA work RAM to VDP2 RAM, 4096                         2216.00   2224.00
DMA work RAM to VDP2 colours, 1024                      624.00    632.00
DMA work RAM to VDP1 RAM, 4096                         2200.00   2224.00
DMA work RAM to sound RAM, 1024                        9696.00   9712.00
DMA cartridge to work RAM, 4096                       17184.00  17200.00
DMA cartridge to VDP1 RAM, 4096                       16424.00  16360.00
DMA cartridge to VDP2 RAM, 4096                       16432.00  16360.00
DMA VDP2 RAM to work RAM, 1024                         4320.00   4320.00
DMA work RAM to VDP2 RAM, 64                            144.00    136.00  *
64 work RAM reads in a DMA work RAM to VDP1            1680.00   1712.00
64 work RAM reads in a DMA work RAM to sound          10744.00  10784.00
64 work RAM reads in a DMA cartridge to VDP1           1136.00   1176.00  *
64 work RAM reads in a DMA cartridge to work RAM       5424.00   5456.00
64 VDP2 writes in a DMA cartridge to work RAM          5176.00   5144.00
64 VDP2 writes in a DMA cartridge to VDP1              4960.00   4880.00
64 VDP2 writes in a DMA work RAM to VDP1               1424.00   1400.00
64 low RAM reads in a DMA work RAM to VDP1             1704.00   1712.00
draw nothing                                            328.00    336.00
draw 32 local origins                                   752.00    736.00
draw sprite 8x8, 16 colours                             424.00    392.00  *
draw sprite 16x16, 16 colours                           728.00    704.00  *
draw sprite 64x64, 16 colours                          5760.00   5760.00
draw sprite 128x64, 16 colours                        10616.00  10632.00
draw sprite 64x128, 16 colours                        11248.00  11248.00
draw sprite 256x128, 16 colours                       40440.00  40440.00
draw sprite 64x64, 256 colours                         5760.00   5760.00
draw sprite 64x64, RGB                                 5760.00   5760.00
draw sprite 64x64, 16 colours, half transparent       11816.00  11896.00
draw sprite 64x64, 16 colours, shaded                  5728.00   5760.00
draw sprite 64x64, 16 colours, mesh                    5488.00   5760.00  *
draw sprite 64x64, 16 colours, no end codes            5760.00   5760.00
draw sprite 64x64, transparent dots                    5760.00   5760.00
draw sprite 64x64 off the screen                        392.00    392.00
draw sprite 64x64 half off the right                   5760.00   5760.00
draw sprite 64x64 half off the left                    5760.00   5768.00
draw sprite 64x64 mirrored                             5760.00   5760.00
draw 16 sprites 16x16                                  8760.00   8824.00
draw scaled sprite 64x64 to 64x64                      5736.00   5760.00
draw scaled sprite 64x64 to 128x128                   20968.00  21000.00
draw scaled sprite 64x64 to 32x32                      2824.00   2840.00
draw distorted sprite 64x64 to 64x64                   5192.00   5200.00
draw distorted sprite 64x64, turned                    9512.00   9512.00
draw polygon 64x64                                     5192.00   5200.00
draw polygon 128x64                                    9272.00   9304.00
draw polygon 64x64, turned                             9480.00   9520.00
draw polygon 64x64, half transparent                  11224.00  11344.00
draw polygon 64x64, shaded                             5192.00   5208.00
draw polygon 256x200                                  54120.00  54160.00
draw polyline 64x64                                     512.00    512.00
draw line, 64 dots                                      328.00    336.00
draw scaled sprite 64x64 to 48x64                      5552.00   5544.00
draw scaled sprite 64x64 to 32x64                      5368.00   5352.00
draw scaled sprite 64x64 to 16x64                      5016.00   5176.00  *
draw scaled sprite 64x64 to 64x16                      1648.00   1664.00
draw distorted sprite 64x64 to 48x64                   5192.00   5200.00
draw distorted sprite 64x64 to 16x64                   5008.00   5208.00  *
draw distorted sprite 64x64 to 64x16                   1496.00   1512.00
draw distorted sprite 64x64, turned, radius 8           992.00   1072.00  *
draw distorted sprite 64x64, turned, radius 24         2792.00   2816.00
draw distorted sprite 64x64, turned, radius 40         5072.00   5080.00
draw distorted sprite 64x64, turned, radius 40, across the left   5072.00   5080.00
draw distorted sprite 64x64, turned, radius 40, across the right   5072.00   5080.00
draw distorted sprite 64x64, turned, radius 40, across the top   5072.00   5080.00
draw distorted sprite 64x64, turned, radius 40, across the bottom   5072.00   5088.00
draw scaled sprite 64x64 to 48x64, fast shrink         4536.00   4552.00
draw scaled sprite 64x64 to 32x64, fast shrink         3304.00   3304.00
draw scaled sprite 64x64 to 16x64, fast shrink         3152.00   3120.00
draw scaled sprite 64x64 to 64x16, fast shrink         1648.00   1664.00
draw distorted sprite 64x64 to 48x64, fast shrink      4168.00   4176.00
draw distorted sprite 64x64 to 16x64, fast shrink      3160.00   3152.00
draw distorted sprite 64x64 to 64x16, fast shrink      1496.00   1512.00
draw distorted sprite 64x64, turned, radius 8, fast shrink    752.00    768.00
draw distorted sprite 64x64, turned, radius 24, fast shrink   2016.00   2000.00
draw distorted sprite 64x64, turned, radius 40, fast shrink   4144.00   4144.00
draw distorted sprite 64x64, turned, radius 40, across the left, fast shrink   4144.00   4144.00
draw distorted sprite 64x64, turned, radius 40, across the right, fast shrink   4144.00   4144.00
draw distorted sprite 64x64, turned, radius 40, across the top, fast shrink   4144.00   4144.00
draw distorted sprite 64x64, turned, radius 40, across the bottom, fast shrink   4144.00   4152.00
draw 16 sprites 8x8, shaded, colours from a table      4080.00   4120.00
draw 16 sprites 8x8, colours from a table              4232.00   4248.00
draw 16 sprites 8x8, shaded                            3848.00   3864.00
draw 16 distorted sprites 8x8                          3960.00   3960.00
draw distorted sprite 64x64 to 600x64, both sides out  30544.00  30600.00
draw distorted sprite 64x64 to 200x64, half off the left   7560.00   7560.00
draw distorted sprite 64x64 to 200x64, half off the right   7560.00   7560.00
draw distorted sprite 64x64 to 64x200, half off the bottom   8256.00   8208.00
draw distorted sprite 64x64 to 64x200, half off the top   8256.00   8208.00
work RAM read32, nop / nops                              10.84     10.75
work RAM read32, 9 nops / nops                           19.08     19.25
work RAM write32, nop / nops                              5.16      5.12
work RAM write32, 13 nops / nops                         15.38     15.62
work RAM line, add / nops                                11.41     11.25
low RAM read16, nop / nops                               10.91     10.75
cartridge read32, nop / nops                             33.00     32.25
VDP2 RAM write16, nop / nops                              5.62      5.34
work RAM read32, nop / work RAM reads                    18.53     19.06
work RAM read32, 9 nops / work RAM reads                 20.75     20.00  *
work RAM write32, nop / work RAM reads                    8.78      8.22  *
work RAM write32, 13 nops / work RAM reads               15.38     15.62
work RAM line, add / work RAM reads                      19.19     19.56
low RAM read16, nop / work RAM reads                     19.19     19.03
cartridge read32, nop / work RAM reads                   39.06     37.75  *
VDP2 RAM write16, nop / work RAM reads                    5.66      5.50
work RAM read32, nop / work RAM writes                   21.91     24.72  *
work RAM read32, 9 nops / work RAM writes                24.58     26.67  *
work RAM write32, nop / work RAM writes                  10.31      8.88  *
work RAM write32, 13 nops / work RAM writes              16.38     16.75
work RAM line, add / work RAM writes                     22.50     25.56  *
low RAM read16, nop / work RAM writes                    23.53     25.19  *
cartridge read32, nop / work RAM writes                  42.06     44.12  *
VDP2 RAM write16, nop / work RAM writes                   5.69      5.59
work RAM read32, nop / work RAM lines                    18.56     18.97
work RAM read32, 9 nops / work RAM lines                 20.83     20.00  *
work RAM write32, nop / work RAM lines                    8.75      8.34  *
work RAM write32, 13 nops / work RAM lines               15.38     15.50
work RAM line, add / work RAM lines                      19.16     19.56
low RAM read16, nop / work RAM lines                     19.19     19.03
cartridge read32, nop / work RAM lines                   39.38     37.81  *
VDP2 RAM write16, nop / work RAM lines                    8.50      5.50  *
work RAM read32, nop / a game's waiting                  21.28     22.75  *
work RAM read32, 9 nops / a game's waiting               24.08     23.00  *
work RAM write32, nop / a game's waiting                  9.91      8.69  *
work RAM write32, 13 nops / a game's waiting             16.12     16.25
work RAM line, add / a game's waiting                    22.12     23.28  *
low RAM read16, nop / a game's waiting                   21.72     22.75  *
cartridge read32, nop / a game's waiting                 41.81     41.31
VDP2 RAM write16, nop / a game's waiting                  9.56      5.56  *
work RAM read32, nop / low RAM reads                     17.78     19.00  *
work RAM read32, 9 nops / low RAM reads                  19.83     20.00
work RAM write32, nop / low RAM reads                     8.31      8.09
work RAM write32, 13 nops / low RAM reads                15.50     15.62
work RAM line, add / low RAM reads                       18.31     19.53  *
low RAM read16, nop / low RAM reads                      18.34     18.91  *
cartridge read32, nop / low RAM reads                    37.44     37.62
VDP2 RAM write16, nop / low RAM reads                     5.66      5.41
work RAM read32, nop / cartridge reads                   32.94     37.09  *
work RAM read32, 9 nops / cartridge reads                38.00     37.58
work RAM write32, nop / cartridge reads                  16.06     14.78  *
work RAM write32, 13 nops / cartridge reads              21.75     20.50  *
work RAM line, add / cartridge reads                     33.75     37.69  *
low RAM read16, nop / cartridge reads                    36.44     37.09
cartridge read32, nop / cartridge reads                  55.25     55.62
VDP2 RAM write16, nop / cartridge reads                   5.78      5.91
cartridge bytes to low RAM / nops                        41.88     41.19
cartridge bytes to work RAM / nops                       36.44     36.56
cartridge bytes to VDP2 RAM / nops                       37.69     36.25  *
cartridge bytes to sound RAM / nops                      38.12     36.25  *
cartridge read8, nop / nops                              32.94     32.31
cartridge bytes to low RAM / a game's waiting            48.94     48.62
cartridge bytes to work RAM / a game's waiting           48.94     45.56  *
cartridge bytes to VDP2 RAM / a game's waiting           46.25     45.62
cartridge bytes to sound RAM / a game's waiting          46.12     45.56
cartridge read8, nop / a game's waiting                  41.75     41.38
cartridge bytes to low RAM / work RAM writes             49.38     49.38
cartridge bytes to work RAM / work RAM writes            49.94     46.81  *
cartridge bytes to VDP2 RAM / work RAM writes            46.56     47.31
cartridge bytes to sound RAM / work RAM writes           46.50     47.62
cartridge read8, nop / work RAM writes                   42.38     44.44  *
VDP2 RAM write16, nop / the picture on                   11.41     11.72
VDP2 RAM write32, nop / the picture on                   11.75     12.69  *
VDP2 RAM write16, 13 nops / the picture on               15.00     15.25
VDP2 RAM read16, nop / the picture on                    60.50     60.50
VDP2 RAM read32, nop / the picture on                    61.00     60.50
VDP2 RAM bank B write16, nop / the picture on            26.44     26.41
VDP2 RAM bank B read16, nop / the picture on            211.25    213.31
VDP2 colours write16, nop / the picture on                4.91      5.12
VDP2 colours read16, nop / the picture on                24.75     23.62  *
VDP2 RAM write32, work RAM read32 / the picture on       16.28     16.59
low RAM to bank A, long words / the picture on           23.62     24.75  *
low RAM to bank B, long words / the picture on           39.25     39.62
low RAM to low RAM, long words / the picture on          13.75     16.06  *
low RAM to bank A, half words / the picture on           14.31     14.31
low RAM to bank B, half words / the picture on           50.00     50.38
low RAM to low RAM, half words / the picture on          12.31     12.75  *
CPU DMA 16 bits, work RAM to VDP2 RAM, 256             3296.00   3296.00
CPU DMA 16 bits, work RAM to colours, 256              3296.00   3288.00
CPU DMA 16 bits, work RAM to work RAM, 256             3032.00   3048.00
CPU DMA 32 bits, work RAM to VDP2 RAM, 128             1728.00   1720.00
CPU DMA 32 bits, cartridge to VDP1 RAM, 128            4200.00   4000.00  *
CPU DMA 32 bits, cartridge to VDP2 RAM, 128            4192.00   4000.00  *
CPU DMA 32 bits, work RAM to work RAM, 128             1592.00   1608.00
CPU DMA 32 bits, low RAM to VDP1 RAM, 128              2656.00   2592.00
CPU DMA 16 bytes, low RAM to VDP2 RAM, 128             2592.00   2528.00
CPU DMA 16 bytes, low RAM to work RAM, 128             2448.00   2496.00
CPU DMA 16 bytes, work RAM to low RAM, 128             2240.00   2224.00
CPU DMA 16 bytes, work RAM to VDP2 RAM, 128             984.00    944.00  *
64 work RAM reads in a CPU DMA 16 bits, work RAM to colours   1952.00   1968.00
64 work RAM writes in a CPU DMA 16 bits, work RAM to colours   1744.00   1760.00
64 VDP2 writes in a CPU DMA 16 bits, work RAM to colours   1752.00   1688.00  *
64 cached reads in a CPU DMA 16 bits, work RAM to colours    720.00    792.00  *
64 work RAM reads in a CPU DMA 16 bytes, low RAM to VDP2 RAM   3544.00   3552.00
64 work RAM writes in a CPU DMA 16 bytes, low RAM to VDP2 RAM   3280.00   3296.00
64 VDP2 writes in a CPU DMA 16 bytes, low RAM to VDP2 RAM   3360.00   3232.00  *
64 cached reads in a CPU DMA 16 bytes, low RAM to VDP2 RAM   1232.00   1200.00
64 work RAM reads in a CPU DMA 32 bits, cartridge to VDP1 RAM   1960.00   3288.00  *
64 work RAM writes in a CPU DMA 32 bits, cartridge to VDP1 RAM   3152.00   3088.00
64 VDP2 writes in a CPU DMA 32 bits, cartridge to VDP1 RAM   3152.00   2952.00  *
64 cached reads in a CPU DMA 32 bits, cartridge to VDP1 RAM    888.00    856.00  *
8 times a write, a cached read, 6 nops in a CPU DMA 16 bytes, low RAM to VDP2 RAM   1840.00   1864.00
2 times a write, 40 nops in a CPU DMA 16 bytes, low RAM to VDP2 RAM   1664.00   1720.00  *
2 times a write, 2 cached reads, 40 nops in a CPU DMA 16 bytes, low RAM to VDP2 RAM   1808.00   1784.00
1 times 2 writes, 80 nops in a CPU DMA 16 bytes, low RAM to VDP2 RAM   1664.00   1704.00
1 times a write, cached read, nop, a write, 80 nops in a CPU DMA 16 bytes, low RAM to VDP2 RAM   1672.00   1720.00
2 times an uncached read, 40 nops in a CPU DMA 16 bytes, low RAM to VDP2 RAM   1672.00   1720.00
CPU DMA 16 bits, work RAM to colours, 256 / a game's waiting   6816.00   7264.00  *
CPU DMA 16 bytes, low RAM to VDP2 RAM, 128 / a game's waiting   3136.00   3072.00
64 work RAM reads in a CPU DMA 16 bytes, low RAM to VDP2 RAM / a game's waiting   3824.00   4584.00  *
64 work RAM writes in a CPU DMA 16 bytes, low RAM to VDP2 RAM / a game's waiting   4136.00   3832.00  *
64 VDP2 writes in a CPU DMA 16 bytes, low RAM to VDP2 RAM / a game's waiting   3944.00   3472.00  *
64 cached reads in a CPU DMA 16 bytes, low RAM to VDP2 RAM / a game's waiting   1384.00   1360.00
8 times a write, a cached read, 6 nops in a CPU DMA 16 bytes, low RAM to VDP2 RAM / a game's waiting   2160.00   2152.00
2 times a write, 40 nops in a CPU DMA 16 bytes, low RAM to VDP2 RAM / a game's waiting   2056.00   2032.00
2 times a write, 2 cached reads, 40 nops in a CPU DMA 16 bytes, low RAM to VDP2 RAM / a game's waiting   2152.00   2120.00
1 times 2 writes, 80 nops in a CPU DMA 16 bytes, low RAM to VDP2 RAM / a game's waiting   2048.00   1984.00  *
1 times a write, cached read, nop, a write, 80 nops in a CPU DMA 16 bytes, low RAM to VDP2 RAM / a game's waiting   1888.00   1928.00
2 times an uncached read, 40 nops in a CPU DMA 16 bytes, low RAM to VDP2 RAM / a game's waiting   2064.00   2032.00
CPU DMA 16 bits, work RAM to colours, 256 / work RAM reads   6176.00   6320.00
CPU DMA 16 bytes, low RAM to VDP2 RAM, 128 / work RAM reads   3096.00   2968.00  *
64 work RAM reads in a CPU DMA 16 bytes, low RAM to VDP2 RAM / work RAM reads   3056.00   4312.00  *
64 work RAM writes in a CPU DMA 16 bytes, low RAM to VDP2 RAM / work RAM reads   4016.00   3648.00  *
64 VDP2 writes in a CPU DMA 16 bytes, low RAM to VDP2 RAM / work RAM reads   3936.00   3440.00  *
64 cached reads in a CPU DMA 16 bytes, low RAM to VDP2 RAM / work RAM reads   1392.00   1376.00
8 times a write, a cached read, 6 nops in a CPU DMA 16 bytes, low RAM to VDP2 RAM / work RAM reads   2168.00   2080.00  *
2 times a write, 40 nops in a CPU DMA 16 bytes, low RAM to VDP2 RAM / work RAM reads   2088.00   1952.00  *
2 times a write, 2 cached reads, 40 nops in a CPU DMA 16 bytes, low RAM to VDP2 RAM / work RAM reads   2136.00   2048.00  *
1 times 2 writes, 80 nops in a CPU DMA 16 bytes, low RAM to VDP2 RAM / work RAM reads   2080.00   1936.00  *
1 times a write, cached read, nop, a write, 80 nops in a CPU DMA 16 bytes, low RAM to VDP2 RAM / work RAM reads   2000.00   1880.00  *
2 times an uncached read, 40 nops in a CPU DMA 16 bytes, low RAM to VDP2 RAM / work RAM reads   2072.00   1968.00  *
CPU DMA 16 bits, work RAM to VDP2 RAM, 256 / the picture on   4080.00   4032.00
CPU DMA 16 bits, work RAM to colours, 256 / the picture on   3856.00   3784.00
CPU DMA 32 bits, work RAM to VDP2 RAM, 128 / the picture on   2080.00   2048.00
CPU DMA 16 bytes, low RAM to VDP2 RAM, 128 / the picture on   3080.00   3104.00
CPU DMA 16 bytes, low RAM to VDP2 RAM bank B, 128 / the picture on  11632.00  11712.00
CPU DMA 16 bytes, work RAM to VDP2 RAM, 128 / the picture on   1752.00   1704.00
