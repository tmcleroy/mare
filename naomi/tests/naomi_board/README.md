# NAOMI board test

A program for a real NAOMI that times the board's parts and shows the numbers on screen. Everything naomicomp's board
model rests on was measured on a Dreamcast, which has the same CPU and graphics chip. This program measures the NAOMI
itself.

The program is this project's own: no Sega code, no BIOS bytes. The BIOS loads it as it loads any game, and the program
takes the board from there. Nothing on the board is changed. Turning the board off ends it.

## What it measures

Six pages, each shown for 15 seconds, then the next. After page 6 it starts again at page 1. All times come from the
SH-4's own timer (80 ns a tick).

| Page | What | The numbers |
|---|---|---|
| 1 CPU and memory | The ten load and store loops `tests/emulators/loops.c` timed on a Dreamcast | CPU cycles a turn of each loop |
| 2 Cartridge | 8,192 16-bit reads through the ROM board's port, and a DMA of 256 KB into main RAM | Time for each, and whether the data read back right |
| 3 Graphics chip | Four scenes of the program's own: 2,000 small triangles, 8 opaque full screens, 16 translucent layers, 4 textured screens | Time to send the polygons; time from the start of the render to the ISP-done and TSP-done interrupts. The textured scene's picture shows on the right |
| 4 Picture timing | The vertical blank and the line, from the interrupt bits and the line counter | A frame, the vertical blank's length, a line; the display registers as the BIOS left them |
| 5 Sound board | The ARM7 counting down 100,000 and 1,100,000 turns; the SH-4 reading the sound chip | Each time, the time of one turn (from the difference), and 4,096 reads of a sound register and of sound RAM |
| 6 I/O | One maple request to the I/O board's microcontroller (the MIE) and its answer | Request to answer, and the answer's first word |

The results are also kept in main RAM at `0x0C01F000`, for a reader of memory: word 0 is `DONE` once the first pass is
through, words 1 to 10 are the loops (cycles × 100, as `loops.c` has them), word 11 is `NBT1`. The rest are in the
order of `enum` in `board_test.c`.

### Not yet

- **Buttons.** The pages turn on their own. Test and start do nothing yet.
- **JVS input read time.** The MIE's own answer is timed, not a JVS read of the controls.
- **Sound start latency** (how long a sample takes to start after it is asked for). Only the ARM7's speed is measured.
- **15 kHz monitors.** The program keeps the display mode the BIOS set, so it should show on any monitor, but only the
  31 kHz mode has been tried (in naomicomp). The header asks for a horizontal monitor.
- **NAOMI 2's second graphics chip** and **encrypted carts** (M1, M2, M4 boards) are not measured.

## What you need

- A NAOMI or NAOMI 2, with a **net DIMM** board, set up to netboot (as for any netboot game). That means a security chip
  (PIC) that lets the board netboot: the "zero-key" PIC most netboot owners already have.
- Something to send the image: a **Raspberry Pi** netboot setup (such as the WiPi image), or a **PC** with a netboot
  tool (such as `netdimm_send` from DragonMinded's `naomi` Python tools, or `triforcetools.py`), on the same network as
  the DIMM or on a crossover cable.
- `naomi_board_test.bin`: the image (from a naomicomp release, or built below).
- A phone, to photograph the screen.

## Running it

1. Turn the NAOMI on and set up the net DIMM as you do for any netboot game. Note the DIMM's IP address (in the
   system menu, under the network settings).
2. Send `naomi_board_test.bin` with your netboot tool. With `netdimm_send`:
   `netdimm_send DIMM_ADDRESS naomi_board_test.bin`, with the address from step 1.
   With a Raspberry Pi netboot setup: put the file where it keeps its games and pick it from its menu.
3. The board loads it like a game. The screen says **MEASURING...** for a few seconds.
4. Page 1 appears. The page number is at the top right. Photograph each page (6 in all). Each stays up for 15 seconds.
   If you miss one, wait: they go round again. The numbers are measured once, so they stay the same each time round.
5. Turn the board off when done.

If the board says **ERROR** and a number instead, photograph that too.

## Sending the results back

Post the six photos in [an issue](https://github.com/tmcleroy/mare/issues), with:

- the board: NAOMI or NAOMI 2, and its region
- the BIOS version (shown at power-on)
- the net DIMM's firmware version (shown on the DIMM's boot screen) and how much memory it has
- the monitor: 31 kHz (VGA) or 15 kHz

Clear, straight-on photos are best: every digit counts.

## How we use the numbers

naomicomp runs the same program. Each number from the board goes beside naomicomp's (below) and the Dreamcast's. Where
they differ, the board model in `machine/` is fixed, and `docs/TIMING.md` and `docs/ACCURACY.md` say "measured on a
NAOMI".

What naomicomp gives today, through the real BIOS boot. Two of its pages:

![Page 1 in naomicomp](../../docs/screenshots/naomi-board-test-page1.png)
![Page 3 in naomicomp](../../docs/screenshots/naomi-board-test-page3.png)

Its numbers:

| Page | naomicomp |
|---|---|
| 1 | 4.00, 19.18, 30.99, 19.18, 46.80, 10.02, 18.18, 76.18, 95.18, 23.99 cycles |
| 2 | 8,192 reads 5,058.72 µs; DMA 333.20 µs; data right |
| 3 | render end 3,480 µs for the first three scenes, 3,838 µs textured (the same for any scene: a fixed time) |
| 4 | frame 16,724.08 µs, vertical blank 978.24 µs, line 31.55 µs; SPG_LOAD 02110353 |
| 5 | an ARM7 turn 1,417 ns; 4,096 sound register or sound RAM reads 5,164.88 µs |
| 6 | MIE answer 216.88 µs, first word 07200083 |

## Building it

```sh
tests/naomi_board/build.sh OUT   # OUT/naomi_board_test.bin, and nbt.zip + nbt.cfg for naomicomp
```

It needs Docker. It builds with Debian trixie's SH-4 compiler (GCC 14). Debian bookworm's GCC 12 is not used: its SH-4
code can branch on a stale T bit (the value a call left) in place of a value read just after the call, and the pages
showed wrong words. `tests/emulators/build_player.sh` still uses GCC 12.

`make_rom.py` writes the NAOMI header: the name, the program's place in the image and in RAM (`0x0C020000`), and where
to start. It also puts a known pattern at `0x100000` for page 2 to read back. The BIOS refuses an image while the
header's word at `0x4FC` is 0 ("ERROR 02 THIS GAME IS NOT ACCEPTABLE BY MAIN BOARD"); `make_rom.py` sets it to
`0xFFFFFFFF`, as an erased ROM reads. That was found in naomicomp, which runs the BIOS's own check.

## Running it in naomicomp

```sh
ln -s ROMS/naomi.zip OUT/naomi.zip     # the BIOS, for the BIOS boot
NAOMICOMP_BIOS_BOOT=1 NAOMICOMP_BIOS_KERNEL=1 build/lib/naomi-headless --game OUT/nbt.cfg --roms OUT/nbt.zip \
    --cpu interp --frames 6100 --shot 1500:page1.png --shot 3300:page3.png
```

Without the two variables naomicomp starts the program itself, without the BIOS; the program then sets 640 × 480 VGA
timing, as nothing else has. `--program OUT/board_test.elf` (with any game) runs it too and prints the ten loop
results.
