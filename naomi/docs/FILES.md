# Files: how MvC2 and CvS2 read their data

A census of how the two games read the cartridge, written to replace the board's register path (the cart's PIO and
DMA registers, the M1 board's decompression, the DIMM board's deciphering, the GD-ROM's sectors) with native code at
the games' own read routines, as the I/O board, BIOS, sound and video were (docs/NATIVE.md). Found by tracing every
cart register access and G1 DMA (`NAOMICOMP_TRACE_CART=1`, with the frame and the caller) over the two recipes below,
and by reading the routines in RAM. No game bytes are kept here; addresses are the games' own (SH-4 main RAM, cart
offsets).

Recipes: MvC2 `--frames 3800 --coin 2300 --press 2450:10:8000` and `--press F:6:0200` every 90 frames from 2600 to
3700 (boot, attract, coin, Start, character select, a fight); CvS2 `--game games/cvs2/game.cfg --frames 3600 --coin
1700 --coin 1750 --press 1900:8:8000` and `--press F:6:0200` every 60 frames from 2100 to 3500.

**Since 2026-12-04 this C++ is only used with `NAOMICOMP_CPU_FIXED=1`.** It counts cycles the way the CPU did before it
had the board's time (docs/TIMING.md); with that on, the default, the game's own code does the reading.

## In short

- **Which boards.** MvC2 (`mvsc2`) is a ROM-board cart: Sega's M1 board, its ROMs read as they are, except an 8 MB
  region (0x08000000-0x087FFFFF, the two interleaved ROMs) of data compressed for the board's M1 decoder. CvS2
  (`cvs2`) is a GD-ROM game on the DIMM board: at power-on the board reads the game's one file off the disc,
  deciphers it (DES, with the key in the security PIC) into its memory, and serves it to the SH-4 through the same cart
  registers as a ROM board. Neither game reads the GD-ROM itself, by sectors or otherwise, after that.
- **One library.** Both read everything through the NAOMI library's cart DMA routine, the same code in both (its
  literal pool apart: where the board word lives), MvC2 also through its M1 variant for the compressed files; and both
  read 64 bytes by PIO (ROM_DATA, 0x5F7008, a halfword at a time) through the library's PIO routine each time a piece
  of music starts (the music streamer reading the stream's header).
- **Already at load.** The DIMM side (the GD-ROM file found through its ISO 9660 directory, read sector by sector from
  the CHD, deciphered) has been done once at load since the port began (runtime/romset.cpp LoadDimmGame): the cart
  image the SH-4 reads is the deciphered game. The M1 decompression was done as the board does it, while the DMA ran;
  it is now done at load too (below).
- **The reads.** MvC2 216 DMAs, 25.2 MB over the recipe (8 of them compressed, 0.66 MB) and 3 PIO reads; CvS2 243
  DMAs, 28.3 MB, and 6 PIO reads. The DMAs are whole files or whole chunks, 32-byte multiples, into main RAM or sound
  RAM. Most are synchronous (the routine waits for the DMA's end); the music streams are asynchronous (the routine
  returns, the game polls).

## The routines

The library's cart DMA routine, `dma(offset r4, destination r5, bytes r6, async r7)`:

| | MvC2 | CvS2 | What |
| --- | --- | --- | --- |
| plain read | 0x0C1F74F0 | 0x0C136210 | r4 &= ~31; waits for SB_GDST to be 0; ROM_OFFSET = board word << 16; DMA_COUNT = r6 / 32; DMA_OFFSET = r4, its high half or'ed with the board word and 0xA000 (bit 31: the board's address moves on; bit 29: uncompressed); SB_GDSTAR = r5, SB_GDLEN = r6, SB_GDDIR = 1, SB_GDEN = 1, SB_GDST = 1. r7 = 0: waits for SB_GDST to clear, then writes 0xC000 to DMA_OFFSET's high half (the board lets the stream go); else returns at once |
| M1 read | 0x0C1FA370 | (none) | the same, DMA_OFFSET's high half or'ed with 0x8000 and its bit 13 cleared (address bit 29: the board decodes what it reads) |
| PIO read | 0x0C1F74C0 | 0x0C1361E0 | `read(offset r4, destination r5, bytes r6)`: ROM_OFFSET = r4, its high half or'ed with the board word and 0x8000 (the address moves on 2 a read); r6 / 2 halfwords read from ROM_DATA (with mov.l: zero-extended) and stored at r5 |
| async poll | 0x0C1F7570 | 0x0C136290 | SB_GDST still 1: returns 0; else writes 0xC000 to DMA_OFFSET's high half, returns 1 |
| board word | 0x0C343D4C | 0x0C293104 | 0x2000 (set at boot by 0x0C1F7440 / 0x0C136160, which also writes it to ROM_OFFSET's high half: frame 588 / 591) |

The DMA's end is SB_GDST going back to 0 and the G1 DMA interrupt (ISTNRM bit 14): the model finishes it `bytes / 4 +
1000` cycles after the start (machine/naomi.cpp G1Dma), noticed at the CPU's next stop. Register 0x5F7068 is written
once a frame by both games (a countdown, 0xFFFE, 0xFFFD, ...; MvC2 0x0C1F7310 from 0x0C0215DE): not a read, ignored as
before.

## MvC2: who reads what, when

The game's files are numbered: a table at 0x0C2285D4 of 840 (cart offset, size) pairs, ended by 0xFFFFFFFF; bit 31 of
the offset marks a compressed file (six of them, all in the M1 region, 0.64 MB decoded). Its loaders, 0x0C022CCC and
0x0C022D4A `load(file r4, destination r5, flag r6)`, set a busy byte (0x0C2D96AA), call 0x0C0238F4 (destination,
size: the cache), then the M1 routine (size rounded up to 32) or the plain one, synchronously, then 0x0C023912 if r6.

| Caller (return address) | Routine | Kind | Reads | Sizes | When | Into |
| --- | --- | --- | --- | --- | --- | --- |
| 0x0C022D2A (loader 0x0C022CCC) | plain | sync | 29 | 0x940-0x21BF60 | boot 631-649, attract 2322, select 2512-2520 | main RAM: 0x0C420000 (fighters' tiles), 0x0CC00000, 0x0CE00000-0x0CE60000 |
| 0x0C022D16 (loader 0x0C022CCC) | M1 | sync | 8 | 0x17A0-0x2B5A0 | boot 648-649, select 2519 | 0x0CE08000, 0x0D082000, 0x0D0C6000, 0x0D2B1000, 0x0D6CC000, 0x0DA00000, 0x0DA28000 |
| 0x0C0219DC (boot) | plain | async | 1 | 0xF0000 | 648 | 0x0DD00000 (cart 0x00250000) |
| 0x0C02819C (sound bank upload) | plain | sync | 100 | 0x800 | 648 | 0x0DA00000, a bounce buffer (cart 0x00600000, then copied on; the poll 0x0C1F7570 first) |
| 0x0C027AF8 | plain | async | 1 | 0x200000 | 1576 (attract) | 0x0C520000 |
| 0x0C022DA8 (loader 0x0C022D4A) | plain | sync | 6 | 0x65C0-0x6BE0 | fight load 3455 | 0x0C568000 ... 0x0CBF8000 (one per fighter and assist) |
| 0x0C022FF8 (fighter loader) | plain | sync | 22 | 0x1A8A0-0xB9000 | fight load 3455-3476 | 0x0C420000 ... (the fighters' data) |
| 0x0C1FA6D8 (the music streamer, a new piece) | PIO | | 3 | 64 | 1075, 1695, 3757 | a stream header in main RAM |
| 0x0C1FB086, 0x0C1FB0E0, 0x0C1FB120, 0x0C1FB14C, 0x0C1FB198, 0x0C1FB1DE, 0x0C1FB254, 0x0C1FB2B0 (the music streamer) | plain | async | 49 | 0x2000 | every ~45 frames while music plays | sound RAM 0x7D3F40, 0x7D5F40, 0x7D7F80, 0x7D9F80 (straight from the cart over the G1 bus; the poll first) |

Bursts: boot 631-649 (132 reads, 10.4 MB, all but one synchronous), attract 1575-1576 (3.1 MB), select 2512-2520 (1.8
MB), fight 3455-3476 (28 reads, 8.8 MB).

## CvS2: who reads what, when

The same library; the loader around 0x0C022A40 (a file table of (offset, size) pairs) calls the plain routine
synchronously (or, for files flagged so, 0x0C13A358 from data already in RAM, not the cart).

| Caller (return address) | Routine | Kind | Reads | Sizes | When | Into |
| --- | --- | --- | --- | --- | --- | --- |
| 0x0C022A86 (the loader) | plain | sync | 114 | 0x960-0x1A3EA0 | boot 638-650, then select and each round's load (1904-1912, 2175-2182, 2568-2575, 2828-2837, 3225-3234) | main RAM 0x0C488800 ... |
| 0x0C022B82 | plain | sync | 8 | 0x1000 | boot 648 | 0x0C500000 (a header read again and again) |
| 0x0C02290E | plain | sync | 1 | 0xD0000 | boot 648 | 0x0DF30000 |
| 0x0C022D42 | plain | sync | 10 | 0x15440-0x6FD00 | attract 1021-1039 | 0x0C700000 ... |
| 0x0C139218 (the music streamer, a new piece) | PIO | | 6 | 64 | 1020, 1908, 2178, 2571, 2833, ... | a stream header in main RAM |
| 0x0C139BC6, 0x0C139C20, 0x0C139C60, 0x0C139C8C, 0x0C139CD8, 0x0C139D1E, 0x0C139D94, 0x0C139DF0 (the music streamer) | plain | async | 110 | 0x2000 | every ~45 frames from 1021 | sound RAM 0x7F3F80, 0x7F5F80, 0x7F7FC0, 0x7F9FC0 (the poll 0x0C136290 1,255 times) |

Bursts: boot 638-650 (88 reads, 15.4 MB), attract 1017-1068 (2.8 MB), then a load at each screen change (select,
the order select, each round).

## Native (2026-11-04)

`machine/files.{h,cpp}`: the plain, M1 and PIO routines are SH-4 native calls (`SH4::SetNativeCall`), recognised by a
CRC-32 of the routine with its literal pool (game.cfg `files_dma`, `files_dma_m1`, `files_pio`: address:bytes:crc;
another build keeps the register path). At the call the C++ does what the routine and the board would, at once:

- the bytes come straight from the cart's image: the plain ones as they are (the DIMM's memory wraps round, 0xFF past
  the end), the compressed ones from the **M1 files decoded at load**: when the game's program is loaded, every file
  its table marks compressed (game.cfg `files_table`, recognised by its CRC too) is decoded with the M1 decoder
  (machine/m1.cpp) into memory, by its cart offset; a read is a copy, zeros past the stream's end as the board gives;
- into the destination as the G1 DMA puts it (main RAM, or sound RAM through the bus);
- the board left as the routine leaves it: ROM_OFFSET, DMA_OFFSET, DMA_COUNT, the board's stream position, SB_GDSTAR,
  SB_GDLEN, SB_GDDIR, SB_GDEN, SB_GDST = 1, and the DMA's end scheduled at the same cycle as the register path would
  (`bytes / 4 + 1000` after the cycle of the SB_GDST write);
- the CPU left as the routine leaves it at its hand-back: synchronous, at the start of the routine's wait for the end
  (+0x60, M1 +0x64), so the game's own loop sees SB_GDST clear when the model's DMA would end, and writes 0xC000 after
  it; asynchronous, returned to the caller. Registers r0-r4, r14, r15, T, the two stack words it writes, and the cycle
  count (the routine's 52 / 54 cycles to there, 16 + the setup's 36 / 38 instructions).
- PIO: the halfwords stored as the routine stores them, ROM_OFFSET and the board's PIO address moved on as the reads
  would, the registers (r0-r6, T) and the cycle count (23 + 6 a halfword) as the routine leaves them at its return.

Where the C++ cannot be exact it does not stand in, and the game's code runs: when the CPU would stop inside the
routine (an event or interrupt due before its last block), when a DMA is still running (the routine's first wait), a
compressed file the table did not give, a destination other than RAM or sound RAM, the interpreter or block-reference
modes. The decoded files stay as they are in save states (made again at load); the board's M1 decoder is not run for a
native read (the routine always lets the stream go before anything could read on).

`NAOMICOMP_FILES_REGISTERS=1` keeps the register path (the routines' code, the board's registers, the M1 decoder as
the DMA runs). `NAOMICOMP_FILES_STATS=1` prints the counts at exit.

### The shadow check

`NAOMICOMP_FILES_SHADOW=1`: at each call the C++ works out what it would leave, then the routine runs by the board's
registers, and where it hands back the two are compared: the cycle count, all sixteen registers and T, the stack words,
ROM_OFFSET, the PIO address, DMA_COUNT, DMA_OFFSET, the stream state, the five SB_GD registers, the DMA's end cycle,
and every byte of the destination.

Over the recipes:

| Game | Reads (DMA + PIO) | Compared | Differ | Not checkable (the CPU stops inside the routine, or a DMA still running) |
| --- | --- | --- | --- | --- |
| MvC2 | 219 (216 + 3) | 216 | 0 | 3 |
| CvS2 | 249 (243 + 6) | 243 | 0 | 6 |

In the default path the same reads go to the C++ (MvC2 216: 7 compressed, 3 PIO; CvS2 243: 5 PIO), and the game's code
runs the rest: those the CPU would stop inside (an event or interrupt due before the routine's last block: MvC2 2,
CvS2 6), and one MvC2 read that waits for an asynchronous DMA still running (the routine's first wait).

### Frame hashes and load times

`--frame-hash` (main RAM and the CPU's registers and cycle count, every frame) over both recipes is identical between
the default path, `NAOMICOMP_FILES_REGISTERS=1` and the build before this change (MvC2 3,800 frames, CvS2 3,600). The
DMA's end comes when the register path's would, so nothing the game sees moves. tools/check.sh passes for both games
(1,600 frames, the translated code against the block interpreter, which runs the register path: the C++ stands in only
for translated code), and the save-state round trip `--state-test 1000:1200` (music stream reads inside it) is the same
after loading, both games.

Load times. In frames they are the same both ways, by construction: the game's own loops wait on the DMA's end, which
comes at the same cycle, so every frame hash matches. From the first read of a load to its last: MvC2 boot 631-649 (19
frames; the game's first cart access is at 588, its boot screen shows from about 650), character select 2512-2520
(9), select to fight 3455-3476 (22); CvS2 boot 638-650 (13), a round's load 2175-2182 (8). The game, not the reading,
sets those: the model's G1 DMA moves 4 bytes a cycle (MvC2's 10.4 MB boot load is 13 ms of it), the rest is the
game's own work between files and its waits for the frame.

CPU time (naomi-headless from a state saved just before each load, user seconds, four rounds alternating, start-up
(the set and the state loaded, run alone) taken off):

| Window | Native | Register path |
| --- | --- | --- |
| MvC2 boot load, frames 600-660 | 0.33, 0.24, 0.25, 0.23 | 0.21, 0.25, 0.25, 0.17 |
| MvC2 character select, 2500-2530 | 0.59, 0.44, 0.44, 0.53 | 0.47, 0.45, 0.49, 0.41 |
| MvC2 select to fight, 3440-3480 | 1.14, 0.96, 0.94, 1.05 | 0.94, 0.98, 0.98, 0.98 |
| CvS2 boot load, 600-660 | 0.20, 0.17, 0.14, 0.33 | 0.14, 0.05, 0.22, 0.17 |
| CvS2 a round's load, 2170-2190 | 0.63, 0.91, 0.97, 0.94 | 0.82, 0.86, 1.08, 1.07 |

The same within the noise of a loaded machine: the board's register path was already C++ doing a copy per DMA (the
reads were never the cost); what the frames cost is the game's code and the rest of the board running through them.

## What is left

- The DMA's end is still the model's event (SB_GDST and the G1 interrupt): the game polls and waits on it, so the
  frames come out the same; a load in no time would change the frame timing (a later step, with the frame hashes
  allowed to change).
- A GD-ROM game reading the disc while it runs (the GD-ROM drive's own protocol, on the NAOMI's GD-ROM boards without
  a DIMM, or a DIMM game reading more than its one file) is not needed by these two and not written.
