# Sound: how MvC2 and CvS2 drive the AICA

A census of the sound side of both games, written to plan a native C++ sound driver in place of the interpreted ARM7
program (as cps2recomp's sound/driver.cpp replaced Capcom's Z80 QSound driver). Facts were found by watching the
running games (every SH-4 and ARM access to sound RAM and the AICA's registers, counted by code address; the SH-4
library's entry points hooked with their arguments; cart DMA traced) and by reading the ARM program in sound RAM.
Runs: MvC2 3800 frames (boot, attract, coin, select, the first seconds of a fight), CvS2 3000 frames (the same). No
game or driver bytes are kept here; addresses are the games' own (SH-4 main RAM, sound RAM as the ARM sees it, cart
offsets).

Since 2026-11-04 the driver runs in C++ in place of the ARM (section 6: machine/aica_driver*), checked against the ARM
piece of work by piece of work; what it does not provide it hands to the ARM, a task at a time.

## In short

- Both games use the same driver family: Sega AM2's **AICA sound driver** ("AM2/AICAsoundDrv", with Y. Takeda's
  sequencer). MvC2 carries version 1.76 (1999-09-20, sequencer 1.30), CvS2 version 1.78f (2000-07-19, sequencer
  1.33). Hand-written ARM assembly. Same layout and protocol, different builds: of MvC2's 10,434 code words, 10,235
  line up instruction for instruction with CvS2's 11,026 (branch targets and tables move).
- The SH-4 talks to it through **a 64-word ring of MIDI-like command words at sound RAM 0x400** (one word per
  message, the driver clears each slot as it takes it) and a handful of status words in a header at 0x40-0x1FF.
  No mailbox interrupts: the ARM never interrupts the SH-4, the SH-4 never interrupts the ARM, nothing uses G2 DMA.
- **Music is not sequenced: it is streamed.** Both games play their music as stereo ADPCM streams: the cart's (or
  DIMM's) bytes go by G1 DMA straight into four 8 KB buffers near the top of sound RAM, two looping voices play them,
  and the SH-4 refills a half as the driver reports the play position. Sound effects and voices are played by the
  driver (one-shot notes and short sequences from the uploaded banks).
- The driver's clock is **AICA timer B at about 1 kHz** (reload 0xD4: every 44 samples). It writes the AICA's voice
  registers only when something happens (a note starts or stops, a volume, pan or pitch changes, an effect program
  loads), not every tick: about 17 register writes per note start.

## 1. The SH-4 side

### MvC2 (library "libsnd0.93-19990920", code 0x0C1F2800-0x0C1F3F60, stream module 0x0C1FA370-0x0C1FB3xx)

The game's own sound code (Capcom's) sits at 0x0C033C00-0x0C035300 and calls the library; one game routine
(called from 0x0C033C92) also writes the ring itself through the library's slot accessors (sound effect requests).

| Entry | Called from | What (arguments) | How often (3800-frame run) |
| --- | --- | --- | --- |
| 0x0C1F2B20 | 0x0C021996 (start-up) | Start the driver: MEM8MB on (0x2800 = 0x200), ARM held in reset (0x2C00 = 1), the driver copied by PIO from main RAM 0x0CC00000 into sound RAM 0 (0xE780 bytes), header words 0x50 and 0x60-0x7C written, ARM released, then polls 0x5C until the driver writes "INIT" there | once (frame 631) |
| 0x0C1F2CB0 | 0x0C03418E, 0x0C0341B0, 0x0C03421C, 0x0C03424C | Load a sample/tone bank: r4 the staging copy in main RAM (0x0C420000 or 0x0CC00000), r5 the bank slot (0, 1, 7), r6 its size. PIO copy into sound RAM from 0x10000 up, slot table at 0x60-0x7C, handshake through 0xB0 (written) and 0xB4 (polled) | 4 |
| 0x0C1F30C0, 0x0C1F2DF0, 0x0C1F31C0, 0x0C1F2F50 | 0x0C034200/30, 0x0C022EFE, 0x0C022EEE, 0x0C022ECC | The same, spread over frames while a fight loads: 0x0C1F2F50 copies a piece per call (68 calls) into 0x30DFF8-0x3DDA00 | 1-68 |
| 0x0C1F3240 | game, ~15 places | Send one command: word = r5 (status, data 1) \| r6 << 16 (data 2) \| r4 << 24 (data 3) | ~40 |
| 0x0C1F3340 | 0x0C03400C-0x0C034048, 0x0C03444C, 0x0C0349EA | Send a control change (r4 the port 1-7, r6 the controller and status, r7 the value) | 37 (bursts of 7) |
| 0x0C1F35D0 / 0x0C1F3600 | the two above, the stream module, the game | Read / write one ring slot (the slot must read 0 before it is written) | ~1800 each |
| 0x0C1F3860 | 0x0C034176 ... 0x0C034252 | Read the driver's status word at 0x88 (after bank loads) | 7 |
| 0x0C1FA450 | 0x0C033FB6 | Stream module start-up | once |
| 0x0C1FA6A0, 0x0C1FAEC0, 0x0C1FAF10 | game | Open / start / stop-or-fade a music stream | 3, 3, 6 |
| 0x0C1FAF80 | 0x0C034292 | **Per frame**: the stream service. Reads the play position (0x0C1F3C20: sound RAM 0x174), refills a buffer half by G1 DMA when one has been played (8 KB, uncompressed, from cart offsets around 0x1EC0000), writes the stream's parameter block (0x0C1F3AC0: 0x180-0x1BC) and sends two volume commands (A2 10 7F, A2 18 7F) | every frame from 1076 |
| 0x0C1FA8B0 | 0x0C028400 | **Per frame**: stream volume bookkeeping (no sound RAM access of its own) | every frame |
| 0x0C1F3D40, 0x0C1F3D90 | stream module | Stop a stream: key-off written **directly to the AICA's voice registers** from the SH-4 (voices 1+2 or 4+5: reg 0 read, then 0x03FD and 0x83FD written, KYONB off and KYONEX), then A1 12 | 3, 7 |
| 0x0C1F3880, 3B80, 3C50, 3EA0, 3EC0, 3ED0, 3F30, 3F40 | stream module | Stream set-up (header words 0xA0-0xA8, 0x10C-0x110, 0x16C-0x170) | 1-3 |

The SH-4 also writes AICA register 0x289C (SCIEB) once after the driver starts (0x80: it turns off the driver's
MIDI-input interrupt and leaves timer B). Apart from that and the stream key-offs it touches no AICA register; it
never reads the AICA's interrupt registers, and no AICA interrupt reaches Holly (MCIEB is set to 0x20 by the
driver, but the ARM never raises MCIPD).

### CvS2 (library "libsnd Ver.1.05a Build:Mar 16 2001", code 0x0C130000-0x0C134000, stream module 0x0C138F90-0x0C139E00)

A different (later) SH-4 library over the same protocol. Every sound RAM and AICA access goes through two
G2-bus helpers (0x0C131C40 write: r4 value, r5 address, r6 size; 0x0C131C66 read: r4 address), which go through
syG2 (0x0C14E3D0 read, 0x0C14E6F0 write): these suspend the four G2 DMA channels around each access (writes to
0x5F781C/3C/5C/7C, 144,660 each in the run), the board's workaround for G2 FIFO hazards. Capcom's game-side sound code
is again at 0x0C0340xx-0x0C0356xx.

| Entry | Called from | What | How often (3000-frame run) |
| --- | --- | --- | --- |
| 0x0C1320C2 | 0x0C0340AE | Start the driver (staging 0x0C500000, 0xF7E0 bytes; the header itself says 0xF7C8), "INIT" polled at 0x5C (61,589 reads) | once (frame 638) |
| 0x0C132304 | 0x0C0340C4, 0x0C034A9A | Load a bank: r4 staging (0x0CE00000), r5 the slot (1, 3), r6 the size (0xAEC80, 0x1C300); handshake at 0xB4 | 2+ |
| 0x0C132E3E | game (0x0C034288 sound requests), the library | Send one command word (r4); written into the ring at 0x400 | ~70 |
| 0x0C132C08 | 0x0C034462 | Control change for a port (r4 port) | ~25 |
| 0x0C132B38, 0x0C132A50, 0x0C132EBE | game | System command (A0), port settings | few |
| 0x0C1391E0, 0x0C1393F0, 0x0C139A00 | 0x0C03433E, 0x0C03469C, 0x0C03435E | Open / start a music stream | ~5 each |
| 0x0C139A50 | 0x0C034410 | Stop a stream: like MvC2, key-off **written by the SH-4 to the AICA voice registers** (voices 0+1, 8+9, 14+15, 22+23 seen: 0x03FF then 0x83FF), then A1 02 | 4 |
| 0x0C139AC0 | 0x0C0347C6 | **Per frame**: the stream service; reads the play position at 0x114 (0x0C133498), refills 8 KB halves by G1 DMA from the DIMM (offsets around 0x5FF0000 and 0x59D0000) | every frame from ~1020 |

### The command ring and the header (both games)

- **Ring**: 64 words at sound RAM 0x400-0x4FF. The SH-4 writes the next slot (it keeps its own write index and
  checks the slot reads 0); the driver keeps its read index at 0x44, takes any non-zero word, writes 0 back, copies the
  raw word to 0x48 and the byte-swapped one to 0x4C, and moves it into its own 256-entry queue (MvC2 at 0xB400) unless
  that is full. The main loop then runs up to a set number of queued commands per pass. No other handshake: a free
  slot is a zero word.
- An A0 word is also given to the sequencer at once (the ring reader's code falls through into that call), and
  A8-AD words go only to it.
- **Word format** (as the SH-4 writes it, little-endian): byte 0 a MIDI status byte, byte 1 data 1, byte 2 data 2,
  byte 3 a port or extra. The driver dispatches on the status's top nibble: 0x8-0xE are MIDI channel messages
  (note off/on, controllers, program, pitch bend: control changes are how the games set per-port volume, controller
  0x27), 0xA0-0xAF (the "polyphonic pressure" range) are the driver's own system commands, 0xF0-0xFF system messages.
  Seen in the runs (status data1 data2 [data3]):
  - A0 xx (system: 18 often, 08, 01, 03, 10 with a volume and a channel, 04 with a volume);
  - A1 00/01/02/11/12 (stream start/stop bookkeeping);
  - A2 nn vv (stream channel volume: MvC2 every frame, CvS2 at stream starts);
  - A8 nn (select a set, around bank loads);
  - **A9 set sound [port]: play a sound** (data 1 picks a set: 0x3D and 0x3E in MvC2, 0x32-0x36 in CvS2; data 2 the
    sound; CvS2 also gives a port, 0-9) - the sound effects and voices;
  - BF 27 7F port (controller 0x27 = the port's volume), BF 2A 40 07;
  - FF (CvS2 only, at start).
- **Header** (0x40-0x1FF; offsets as the driver sees them): 0x40 a main-loop pass counter (MvC2), 0x44 ring read
  index, 0x48/0x4C the last command, 0x50 and 0x60-0x7C written by the SH-4 at start (the bank slot table), 0x54 the
  driver's size, 0x58 a checksum word (the driver's code from 0x500, negated sum), 0x5C "INIT" once running, 0x80-0x8C
  the memory layout (MvC2: 0xB280, 0x10000, 0x7C3F40, 0x4025FC; CvS2: 0xC280, 0x10000, 0x7E3F80, 0x71DB18; 0x88 is
  read back after loads), 0xA0-0xA8 stream set-up, 0xB0/0xB4 the bank-load handshake, 0xE8/0xEC the driver's load
  statistics, 0x10C-0x110/0x16C-0x170 stream set-up, 0x174 (MvC2) / 0x114 (CvS2) the stream play position (read
  each frame), 0x180-0x1BC (MvC2) / 0x120-0x12C (CvS2) the stream parameters (written each frame by the stream
  service).

## 2. The upload: what is in sound RAM

| Sound RAM | MvC2 | CvS2 |
| --- | --- | --- |
| 0x0000-0x04FF | vectors, version string, header, command ring | same |
| 0x0500-... | driver code and tables to 0xA898 (checksummed range), 0xE780 bytes uploaded | code to 0xB1E4, 0xF7C8 bytes |
| work RAM | 0xB000-0xFFFF (cleared at reset; stack 0xB100/0xB200, command queue 0xB400, out queue 0xDA00) | 0xC000-0xFFFF |
| 0x10000-... | bank slots: 0x21BF60 (slot 0) + 0xE20C0 (slot 1) + 0x1E100 (slot 7, reloaded per fight), fight pieces at 0x30DFF8-0x3DDA00; about 3.4 MB written in the run | 0xAEC80 (slot 1) + 0x1C300 / 0x16580 (slot 3); about 1.1 MB in the run (to 0xDE4E4) |
| stream buffers | 4 x 8 KB at 0x7D3F40, 0x7D5F40, 0x7D7F80, 0x7D9F80 | 4 x 8 KB at 0x7F3F80, 0x7F5F80, 0x7F7FC0, 0x7F9FC0 |
| DSP delay ring | 0x7E0000-0x7FFFFF (RBP/RBL written by the driver: 64K words) | (written by the driver too; not decoded) |

Where it comes from:

- **MvC2** (M1 cart): the driver is plain (not M1-compressed) at cart offset 0x800000, 0xE780 bytes, G1 DMA to main RAM
  0x0CC00000, then copied by the SH-4. Banks are plain too: cart 0x733FDE0 (0x21BF60 bytes) to 0x0C420000, 0x725DD20
  (0xE20C0) to 0x0CC00000, 0x12A4120 (0x1E100) to 0x0C420000, fight pieces from 0x3701020 (0xBF000) and 0x37C0020
  (0x4A620); each then copied by PIO into sound RAM. **None of the sound data is in the M1-compressed streams**
  (game.cfg m1_streams covers the program's first file only). Music: 8 KB pieces by G1 DMA straight to sound RAM
  (the DMA's destination is the sound RAM mirror at 0x00FDxxxx), from cart offsets around 0x1ECB1E0 on.
- **CvS2** (GD-ROM via the DIMM): the driver at DIMM offset 0x800000 (0xF7E0 bytes) to 0x0C500000; banks from
  0x7CDC2A0 (0xAEC80), 0x7DC1C00 (0x1C300), 0x7DAB680 (0x16580) to 0x0CE00000, then PIO. The game also keeps a main-RAM
  copy of a run of banks (0x7D8AF20-0x7F407C0 to 0x0DA91000-0x0DD00000). Music by G1 DMA straight into sound RAM
  (0x00FF3F80 ...).

## 3. The ARM driver

Hand-written ARM (not compiled): calls are `stmdb sp!, {pc}; nop; b target`, returns `ldm sp!, {pc}`; registers
r12 = work area (MvC2 0xB200, CvS2 0xC200), r11 = 0x802800 (the AICA's common registers) in the interrupt code.

- **Vectors**: reset at 0x510; undefined/SWI/aborts/IRQ all to one stop routine (MvC2 0x1110, CvS2 0x1100); FIQ at
  0xC40 (CvS2 0xC20). Only the FIQ is used.
- **Reset**: clears 0xB000-0xFFFF, checksums itself, sets up the AICA (MVOL 15, DMEA 0, TIMB = 0xD4, SCIEB = 0x88:
  timer B and MIDI input, SCILV0-2 = 0x80/0x08/0, MCIEB = 0x20, INTCLR x4), the two external-input mixer slots
  (0x2040/0x2044), then writes "INIT" to 0x5C and enters the main loop with interrupts on.
- **Main loop** (0x5EC in both; the addresses after this are MvC2's): a fixed round of tasks, called one after
  another forever (MvC2 11, CvS2 10): a pass counter (MvC2 only); the **command executor** (0x688: takes up to
  [r12+2] queued commands and runs 0x41C4, the dispatcher by status nibble with jump tables for the A0-AF system
  commands); the **ring reader** (0x710: ring at 0x400 into the queue; with a debugging flag set it also echoes
  commands to an out queue); bank registration (0x838) and DSP/stream housekeeping (0x8BC); a wait on a pause flag in
  its work RAM (0x974, 0xDD00); the **voice-end scan** (0x9A4: one voice per pass through the monitor registers,
  MSLC at 0x280D then 0x2810/0x2814, plus each voice's reg 0, to free voices that have ended); the MIDI-input parser (0x28F8, unused on the board); the **tick consumer** (0xF14: for each pending
  timer tick, the work for a group of 8 voices ([r12+0x25] steps by 8), so every voice every 8 ticks, and the
  slower counters); 0x6D4; and 0x68D8, the sequencer: 16 tracks playing sequences from the banks (the sound effects
  and voices: A9 starts one), whose events are MIDI messages put in the command queue like the SH-4's.
- **FIQ** (0xC40): reads INTREQ (0x2D00). Level 1 = timer B: reload TIMB = 0xD4, count a tick ([r12+0x20], read by
  0xF14) and a second counter, and unless already busy, with interrupts back on, run the sequencer's clock (0x6810:
  each track's time less its tempo, its fade) and the load statistics (0xD1C); then SCIRE = 0x80 and INTCLR x4. Level
  2 = MIDI input bytes.
- **Tick rate**: timer B counts every sample from 0xD4, so it would fire every 44 samples, 1002.3 Hz; on the model
  the nested entry (below, "Surprising") reloads it again one sample later, so ticks come two at a time every 45
  samples (980 Hz).
- **How it plays a note** (MvC2 0x37E0-0x3CB0, the same shape in CvS2): it takes a free voice (from a ring of the 64),
  copies the tone record from the bank into the voice's registers: 0x10 (AR/D1R/D2R), 0x14 (RR/DL/KRS/LPSLNK), 0x1C
  (LFO), the filter envelope 0x2C-0x44 (FLV0-4, FAR/FD1R/FD2R/FRR) when the tone has one, 0x28 (Q) and 0x29 (TL),
  0x24/0x25 (DISDL, DIPAN), 0x20 (ISEL/IMXL: the DSP send), 0x00-0x0C (PCMS, SA, LSA, LEA), 0x18 (octave and FNS),
  then key on (reg 0's high byte: KYONB, then KYONB|KYONEX) and 0x1D. About 17 writes, ~50 samples after the command
  reached the ring. Later writes per voice: pitch (0x18), LFO (0x1C), TL (0x29); key off.
- **Streams**: A1 commands start a stream's two voices (code 0x5054-0x5510 in MvC2: SA in the buffers, PCMS 3 = ADPCM
  long stream, looping); A2 sets their TL (MvC2: two TL byte writes a frame).
- **Effects DSP**: programs loaded into COEF/MADRS/MPRO (0x3000-0x45C4) by 0x2770/0x279C (MvC2: 3,044 writes in the
  run, CvS2 1,138), the effect returns at 0x2000-0x203C, the delay ring at 0x2804.
- **Write counts** in the runs (MvC2 / CvS2), apart from the interrupt's own (TIMB, SCIRE, INTCLR x4 per tick): note
  starts 588 / 34, voice clears 589 / 31 (plus 64 at start-up), stream TL 1,760 / 2, LFO 546 / 0, DSP 3,044 /
  1,138, MSLC 67,763 / 78,709.

**Same driver in both games?** Same family and protocol (ring, header, command set, main loop, FIQ, voice
programming), not the same build: v1.76 vs v1.78f, CvS2 ~600 more code words and one fewer main-loop task, and every
address moved. A native driver needs to know which version it has (as cps2recomp's SoundDriver::Knows) and carry the
two sets of addresses and table locations, or be written once from the newer one and checked against both.

## 4. A native driver: what it replaces, what stays, the check

**Replaces**: the ARM and its program. In: the ring words at 0x400 (and the header words the SH-4 writes: bank slot
table, bank-load handshake, stream parameters). Out: the AICA register writes, and the words the SH-4 reads back (0x5C
"INIT", the ring slots cleared, 0x44, 0x88, 0xB4, the stream position at 0x174/0x114, the load statistics), plus
whatever the driver keeps in its own work RAM (only the driver reads it).

**Stays**: the AICA model (voices, envelopes, LFOs, DSP, timers) as cps2recomp kept its QSound model; the SH-4's own
library (translated game code); the uploads (the driver image is still copied to sound RAM by the game and can be
used to recognise the version and read its tables; the banks hold the tone records and samples the driver reads); the
SH-4's direct key-offs of stream voices (they bypass the driver, so the native one must expect voices to change under
it).

**What it must reproduce**:
- the command set the two games use (A0, A1, A2, A8, A9, the channel controllers, FF) - the MIDI-input path, the
  debugging echo and the unused channel messages can wait;
- voice allocation (top down) and voice freeing, which reads the AICA's monitor registers (the voice's envelope
  state and loop-end flag): the native driver has to read the model's state at the same moments, as the QSound driver
  did with ADPCM ends;
- the tick work: 8 voices' envelope/volume per tick, the 16 fades, the 16 sequencer tracks (tempo from the ticks);
- the DSP program loads and effect sends;
- stream voices: start, volume, and the play position the SH-4 polls.

**The check** (like `--sound check`): run the ARM and the native driver side by side. The ARM does the real work; the
native one, in shadow mode, reads the ring when the ARM's ring reader takes a word (hook the ARM at 0x710's take), and
does each piece of work when the ARM starts it: a command when 0x41C4 is entered, a tick when 0xF14 consumes one, a
FIQ tick at 0xCAC. Both lists of AICA register writes (offset, value, size, order) must be equal per piece of work;
the interrupt's own TIMB/SCIRE/INTCLR writes and the MSLC (0x280D) monitor selects can be compared or filtered.
Compare also the words the SH-4 reads back (0x174/0x114, 0x88, 0xB4). Two versions mean two runs of the check.

**Size and difficulty**: MvC2's driver is ~10,400 ARM words of code and tables (0x500-0xA898), CvS2's ~11,000; the
Z80 QSound driver cps2recomp replaced was ~16 KB and became 1,300 lines of C++. Expect 3,000-5,000 lines here, two to
four times the QSound job: a bigger chip interface (64 voices with ~20 registers each, filter envelope, LFO, DSP
programs), a MIDI-style sequencer, a stream path, and two builds. The parts the games actually exercise are a subset
(no MIDI input, few channel messages), which a census of commands over long play (fights, all characters, endings)
would bound before starting. The work is mechanical once the check exists; the main risks are timing (the ARM's
commands land a sample or two apart and the voice-end scan depends on when it looks) and the version split.

## 5. Surprising

- **Music bypasses the driver's sequencer entirely**: it is streamed ADPCM from the cart/DIMM by G1 DMA into sound
  RAM, and the SH-4 itself keys stream voices off through the AICA registers. A native driver need only start the
  stream voices and report their position; the game keeps doing the streaming. (The upload's bank data is sound
  effects, voices and short jingles.)
- **Each timer-B interrupt is taken twice in the current model.** The FIQ handler turns interrupts back on (to run the
  fades) before it clears the timer's pending bit (SCIRE comes after), and machine/aica.cpp holds the FIQ line while
  SCIPD & SCIEB is set, so the handler re-enters one sample later, sees level 1 again, reloads TIMB and counts a second
  tick: 1,962 handler entries a second instead of 1,002 (intervals alternate 1 and 44 samples), in both games. If the
  hardware drops the line on the INTREQ read or edge-triggers the ARM's FIQ, the model runs the driver's tick work
  (envelopes, fades, sequencer tempo) at twice the board's rate. Against that: the handler is written for nesting (a
  nested entry skips the stack switch at 0xC4C-0xC60, the fades are guarded by a busy flag at [r12+3], a nested level-1
  entry only counts the tick and acknowledges), so its authors expected the FIQ to come again while it runs, as a line
  held until INTCLR (as the model holds it) makes it. Left as it is; to settle by ear against a board's recording, or
  against the hardware's documentation or
  another emulator before the native driver copies it.
- The AICA model does not implement the voice filter (Q, FLV0-4 and the filter envelope are stored, not used), and the
  driver writes them for every note with a filter envelope: a fidelity gap in the model, separate from the driver.
- The driver has a full MIDI-input parser (the AICA's MIDI-in port, interrupt level 2) and a debugging echo of every
  command: development hooks left in the arcade build. MvC2's SH-4 library turns the MIDI interrupt off right after
  start.
- CvS2's library wraps every single sound RAM access in G2 DMA suspend/resume (four register writes before, four after),
  even when no G2 DMA runs: 144,660 writes per channel register in 50 seconds.
- Neither game uses the AICA's interrupts to the SH-4 or G2 DMA to sound RAM; everything is PIO plus polling, and the
  music is G1 DMA (cart to sound RAM) - one bus, not the G2 DMA the AICA usually gets on a Dreamcast.

## 6. The native driver (2026-11-04)

machine/aica_driver.{h,cpp} (start, main loop, interrupt, queues, voices), aica_driver_notes.cpp (commands, notes,
channels, streams), aica_driver_tracks.cpp (the sequencer), aica_driver_layout.h (where things are), and the check
in aica_driver_check.{h,cpp}. Written in C++ from what the ARM program does (the comments give its routines'
addresses, 1.76's), as cps2recomp's sound/driver.cpp was from the Z80 program; no driver bytes in the repo: the
tables it reads (pitch, pan, levels, the effect outputs' defaults) are read from sound RAM, where the game put the
program.

**Which build.** When the SH-4 lets the ARM go (0x2C00 bit 0 cleared), the AICA hashes the uploaded program (sound
RAM 0x500-0xAFFF: the code and tables of both builds) and looks for a build it knows (AicaDriver::Recognise, as
cps2recomp's SoundDriver::Knows): 1.76 (MvC2) and 1.78f (CvS2). Anything else, and NAOMICOMP_SOUND_ARM=1, keeps the
ARM; an unknown build says so with its hash.

**Its state is the ARM program's.** The driver keeps everything where the ARM program keeps it: the header and ring
the SH-4 shares, its work RAM (the same layout in both builds, from 0xB000 in 1.76 and 0xC000 in 1.78f: variables,
command queue, 64 channels, 64 voices, slot maps, 8 bank slots, free rings, 16 sequencer tracks), and it reaches
sound RAM and the AICA's registers through the ARM's addresses (Arm7Bus: RAM at 0, registers at 0x800000), so every
write goes through the AICA model as the ARM's did. That makes it checkable byte for byte, keeps save states simple
(the AICA keeps only its place in the main loop and its time), and makes the two builds one program with a table of
addresses (aica_driver_layout.h: the work base, the code-area tables, the handler addresses it stores in work RAM)
and a flag for 1.78f's few differences (a pan law in mono, A0 00 08/09 with the effect returns' levels kept in work
RAM, streams closed by their voices' end and stopped by ending them, the resets that keep the sound effects'
channels, the out queue's tick moved into the interrupt, 10 tasks, the tracks 0x48 bytes further on).

**Its time.** In place of the ARM (Aica::RunDriver) it runs on the ARM's clock (64 of the model's ARM cycles a sample):
- the interrupt as the model makes the ARM take it: the first half (INTREQ read, TIMB reloaded, the tick counted) in
  the sample the line rose; the handler turns interrupts on again with timer B still pending, so the FIQ is taken
  again at once: on the ARM that is ~70 cycles later, in the next sample, so there the nested entry (TIMB reloaded
  again, a second tick counted, acknowledged) and the rest (the sequencer's clock, the counts) happen. Timer B so runs
  every 45 samples with two ticks each time, as on the ARM;
- the main loop's tasks in turn, each taking the ARM's measured average time (NAOMICOMP_SOUND_SHADOW_COSTS prints
  them: the round is ~1,170 cycles idle, ~18 samples), plus ~800 cycles a command, 500 a sound started, 7 a word
  filled and 10 a word copied (an effects program load is ~250,000 cycles: 4,000 samples, during which the SH-4 waits
  on the bank handshake); the interrupt comes inside a task's time, as on the ARM; a task's effects come at once, and
  the command task starts 1,100 cycles late (the ARM's time to a command's key on);
- "INIT" is told when the ARM would have (its start takes ~365,000 cycles).
The SH-4 then sees the handshakes (INIT, the bank loads at 0xB4, the stream position) when it did with the ARM: MvC2's
first sound command lands on the same sample as with the ARM.

**The check** (NAOMICOMP_SOUND_SHADOW=1). The ARM runs as before; the C++ driver runs beside it on the ARM's own state:
the ARM is watched at its main loop's call sites and its FIQ handler's entry and return, and at the end of each piece
of work (the start, one task, one interrupt with its nested entry) the C++ does the same piece, starting from sound
RAM as it was when the ARM started it (the ARM's writes since undone) and given what the ARM read along the way: the
AICA's registers (the monitor registers, INTREQ, SCIPD), the ring and header the SH-4 writes, and what an interrupt
changed in the middle of a task. Its AICA register writes (offset, value, size, in order) and what it leaves in sound
RAM's first 64 KB (the header, the ring, work RAM; the ARM's stacks left out) must be the ARM's. Each piece is checked
on its own, so a difference does not carry on. Differences print (the first 20, NAOMICOMP_SOUND_SHADOW_LIMIT), with
the commands the piece took; counts every 10 seconds of sound and at exit. NAOMICOMP_SOUND_SHADOW_WATCH=address
prints the ARM's writes to an address with the cycle; NAOMICOMP_SOUND_SHADOW_SLOW=cycles the long pieces.

**Results** (the recipes: MvC2 3800 frames: attract, a coin at 2300, Start, select, into the fight; CvS2 3600 frames:
two coins, Start, select, a fight):
- beside the ARM: MvC2 1,198,514 pieces of work (780,033 register writes), CvS2 1,326,360 (715,474), none differ;
  run on into the fights (MvC2 6000 frames, CvS2 5400, pressing a button every 90 / 60 frames): MvC2 2,324,605
  pieces (1,306,551 register writes), CvS2 2,207,707 (1,156,037), none differ. The ARM's sound with the check
  running is the same file as without it. (Found on the way: an A0 command from the
  ring also goes to the sequencer; A0 00 01 clears every track and A0 00 03 the sound effects'.)
- in place of the ARM, the sound against the ARM's (`--wav`, the same recipe; scratch tools: loudness and sample
  equality per stretch): the whole run's RMS the same to 0.01 dB (MvC2 -24.61 / -24.60 dB, CvS2 -12.32 / -12.32), every
  5-second stretch within 0.02 dB; where one sound plays at a time, the same sample for sample, shifted by 1 to 26
  samples (MvC2's music 16 samples early, its attract effect 1 late; CvS2's 26 early); where several overlap, each has
  its own shift, so stretches with a fight are 7-70% equal at the best single shift. Both games play into their fights.
- tools/check.sh (translation equivalence, 1600 frames, the native driver on): both games the same frame for frame.

### Handing work back to the ARM

What the C++ does not provide, the ARM does: a piece of work at a time, from a point where the ARM's registers are
known.
- **Where.** The main loop (05EC in both builds) holds nothing in registers between its calls of the tasks: each task
  loads what it needs from r12, the driver's variables. So at a call (`stmdb sp!, {pc}` at 05EC + 12 x task) the ARM
  is fully described by: supervisor mode with interrupts on (the start leaves it so: 05E0-05E8), r12 = work + 0x200,
  sp = work + 0x100 (the start's literal pool, 0558/055C), and in FIQ mode the handler's banked stack, work + 0x200
  (the handler sets it the first time, 0C58, marked by [r12+8] = 1, and keeps it from then on; r10-r12 it reloads on
  every entry). Everything else is scratch. AicaDriver::ArmAt gives that; Aica::PlaceArm sets it (Arm7::Place).
- **When.** Before each task, the C++ tries it on the side (AicaDriver::Try: its reads see sound RAM and the chip's
  registers as they stand, without what a read does; its writes are kept aside and dropped). If it would come to an
  unwritten path, nothing has changed yet: the ARM is placed at that task's call, at the C++'s time, and runs; when
  its main loop calls the next task (an Arm7 hook; the C++ then sets its next task to that one) the C++ goes on. An
  interrupt the ARM takes meanwhile is its own (the state is in work RAM). A MIDI-input interrupt (level 2) is handed
  over the same way: the ARM placed at the next call takes it at once and returns there. Tasks that cannot come to
  anything unwritten (the pass count, the voice-end scan, the ticks, the statistics, the tracks) and those with
  nothing to do are not tried. The hand-backs are counted (Aica::handbacks; naomi-headless prints them) and said
  (the first 20, with what was missing).
- **Proof.** (1) NAOMICOMP_SOUND_TRANSPLANT=97 on the ARM alone: at every 97th main-loop call every register of
  every mode is replaced, by ArmAt's where it gives one and rubbish elsewhere (flags too): MvC2's and CvS2's recipes
  give the same --frame-hash file and the same wav, byte for byte, as without. (2) NAOMICOMP_SOUND_NATIVE=1
  NAOMICOMP_SOUND_SHADOW=1 NAOMICOMP_SOUND_HANDBACK_EVERY=50 (or _AT=N,N...): the C++ runs and hands every 50th task
  to the ARM; each piece the ARM then does (with the interrupts it takes) is checked against the C++ as in the shadow
  check: over the recipes MvC2 hands over 22,770 tasks (23,814 pieces of work checked with the interrupts in them),
  CvS2 25,527 (27,789), none differ; the sound is the native run's to 0.01 dB (MvC2 -24.60 dB, CvS2 -12.33 against
  -12.32). In the default run nothing is handed over in either recipe, and the --frame-hash file and the wav are the
  same, byte for byte, as before the hand-back existed (the tries change nothing). (3) Saved
  states keep the ARM's piece under way: --state-test 1000:1200 with a hand-back every 7 tasks (38,570 of them) is the
  same after loading.

**The probe.** `naomi-headless --load-state S --sound-probe SCRIPT` runs the sound alone from a state saved with the
ARM running (NAOMICOMP_SOUND_ARM=1 --save-state 2000:S): the SH-4 stopped, the script puts command words in the ring
at 0x400 as the SH-4's library does (and can poke sound RAM: a bank's tone made to use a feature, the limit lowered),
and the C++ takes over at the ARM's next main-loop call; with NAOMICOMP_SOUND_SHADOW=1 the ARM runs and the C++ is
checked beside it from its next piece of work. With NAOMICOMP_ARM_COVERAGE the ARM's routines can be seen to have
been reached.

**Written since, each reached with the probe in both builds and checked beside the ARM (none differ):**
- the control changes: modulation (1) and breath (2), with the voices' modulations again (4C2C); sustain (0x40) and
  its release; all sound off (0x78); volume (7) and pan (0xA) with voices playing; 1.78f's effect send level and
  input (0xC, 0xD, 0x2C, 0x2D) and portamento switch (0x41), and its controllers' voices taken by their lists (2804,
  the music's then the sound effects');
- the modulations of the filter envelope (FLV0-4, or FLV3-4 from a controller) and of the amplitude LFO, and negative
  modulation depths;
- a tone's random pitch (31B8: the program's own bytes in turn times a voice register);
- a sound effect over the limit taking another's voice (1D68; 1.76 never takes the list's last, 1.78f takes the first
  of equal priority), and 1.78f's ending of a taken voice's partner and of the scan's look at it (1E90, 1F14), also
  on the ordinary steals;
- A0 01 (master level), 02, 05 and 11 (the level scales), 07 (music tuning), 1A, 1B (MVOL), 1C (1.78f through its
  table), 28/29, 2F (1.78f), 30, 38, 39; A0 00 04/0A/0B/0F/10/20/38 in 1.76; the sequencer's A0 02/03 (a music track
  held and let go);
- the streams' A1 x8-xC (pitch, filter and cutoff, resonance, volume) and A2 x1-x3, x9-xB (pans, sends); A3 (the
  external inputs' levels and pans);
- the copy task (08BC, 1 KB a pass, from the end when it moves up) and the pause (0974: in the ARM's place the task
  is done again, the interrupt going on, until the SH-4 clears the flag).

**Not written, handed to the ARM** (never asked for in these games' runs): the MIDI input interrupt and the MIDI
output, a port opened, closed or played (A5 0x, 5CB0, A6) and the effect settings (A4), mono and legato channels (1E54, 3360), portamento (3A18; 1.78f's
controller 0x41 turns it on), a stereo sample's second voice and a
voice's level or pan with its partner (3CF4, 3C04), a bank using another's samples (2E00). A sound asked of a free
track when none is stays dropped (the ARM program waits forever there).

**Exclusive tones, all kinds** (2026-12-29; until then only 0x81 was written). A tone's +0x22 & 0x83, looked at once per
note on, against the voices of the same channel and port and of the same kind: 0x80 ends those playing the same key
(205C; 1.78f 2204), 0x81 those of its group, +0x23 (20D8; 2274), any other keeps the note from playing while one of its
group plays (2164; 22F4). 1.78f lets the voices go, 1.76 cuts them. Cannon Spike's attract mode uses one of the kinds
that were missing: 145 pieces of work went to the ARM in 4,000 frames.

**A bank after an empty slot** (2026-12-29). The driver's search for a bank by its number (2D94) goes past a slot with none;
the C++ stopped there, so the effects program of Cannon Spike's slot 7 was not loaded (A0 19, twice in 5,100 frames of play).

**Two minutes of play recorded** (2026-12-29), the C++ driver and the ARM on the same presses, compared by program; nobody
listened. Cannon Spike, Power Stone 2 (four times 30 s, both from one moment of a fight kept with the ARM) and Virtua Fighter
4: the C++ about 1 ms before the ARM or less, the same at the start as at the end; no silence more or less; the loudness of
99 % of the tenths of a second within 1.35, 0.97 and 0.41 dB. Played from the start, Power Stone 2 draws other opponents with
the one than with the other: its fights can't be compared that way.

**Port settings** (2026-12-29). A5 1p-6p and A7 0p-1p, value: the port p's bytes 8, 9, 0xA, 0xB, 0xD, 0x14, 0xC and 0xE
(5BBC, 5BCC; 1.78f 6458, 6468); A5 7x the bank the ports' sounds are from. A port that plays starts its sound again with
the setting (5D48): that is still the ARM's. Power Stone 2 sets ports 0 to 2, and in play also plays on them (A6: the ARM's).

## 7. Ikaruga: its own driver, and a custom soundtrack (2026-12-05)

**Its driver.** Ikaruga's ARM program (hash 506E9A931B23EA87) is not Sega's libsnd driver of §3-6 but its own. It ran on
the ARM's interpreter until 2026-12-27; since then it is translated (section 8).

**Its commands.** The SH-4 sends them with a transfer (0x8C02AF68, r4 a descriptor: +8 the commands' address in main
RAM, +12 their length) into the driver's block in sound RAM, 16 bytes each: the first word `kind << 24 | slot << 16 |
0xFF00 | op`, the second the sound's number. Op 1 plays, op 2 stops. Slot 0 is the music: 7 the title, 2 from the mode
select through chapter 1, 4, 6, 0x0B and 8 chapters 2 to 5 as each starts, 3 the boss of chapters 1, 3 and 4, 5
chapter 2's, 9 chapter 5's. Slot 1 has the jingles and the chapters' voices; the other slots the effects. Logged with
NAOMICOMP_SOUNDTRACK_LOG=1, through each chapter to its boss.

**A custom soundtrack** (runtime/soundtrack.h, port/soundtrack.h, from sf3comp's): the game's native call at the
transfer reads slot 0's plays and stops, and a song the player has a file for plays from the file. The music plays on
the AICA's voices 0 to 43 and the effects on 44 to 63 (the music's samples below 0x100000, the shots' at 0x1164DC);
while a file plays those voices and the effects processor's outputs are left out of what is heard (caique's
`silenced` and `silencedEffects`): they play on, so the board, its sound RAM and the reverb's memory in it are the
same as without (online play's state hash covers them). Measured with headless --wav and NAOMICOMP_SILENCE_MUSIC=1: the
title, music only, goes from an RMS of 4542 to 0; play keeps its effects (9504 to 7462). The reverb alone is little of
the sound (play 9504 with it, 9363 without), so the effects lose little with it. The song and the board's frame it
started in are kept with rollback's states and save states (state version 3).

## 8. The other drivers, translated (2026-12-27)

The C++ driver of section 6 is one family's. Every other game's driver is translated instruction by instruction, as the
SH-4's code is, so none of these games needs the interpreter:

| Driver (AicaDriver::Hash) | Games |
|---|---|
| 506E9A931B23EA87 | ausfache bdrdown dolphin fotns ikaruga kofnw kofxi mbaa mslug6 ngbc samsptk senko trizeal undefeat |
| 34A5D2E0B3B99AEB | rumblef rumblef2 |
| 2DE246759A530B7D | sfz3u |
| F060C2F01707E31B | ggisuka |
| E64F7D96715A9366 | psyvar2 |
| 534C46FD852BAA55 | hotd2 |
| 12FD16A7D2F71118 | lupinsho |
| E96822B592B9B5DF | initdexp |
| 8A57D54D21BE6F7D | pjustic |
| 3F6D8C34A0B99D78 | vtennis2 |
| E8C2C0BF95970871 | zombrvn |
| 39626CCB9A28FC21 | crzytaxi |
| 78A3DD989D177F35 | doa2m |

(4E207BB270880783, seen in six games, is no driver: it is empty sound RAM. They let the ARM go before they upload anything,
and it walks over words of nothing until they stop it.)

The C++ driver's games have their own ARM program translated too, for the work it hands back (`sound_driver = c++ HASH`):

| Driver | Games |
|---|---|
| 45D6BAD94356B012 | cspike mvsc2 pstone2 totd |
| 0CCC77ABBAA65E84 | ggxx ggxxac vf4 |
| 890EF5767AFFB86F | cvs2 cvs2mf |

(`translate_arm.py --stops`: before each of the main loop's calls of its tasks, where the C++ driver goes on once a piece is
done, the translation stops if that call is marked in Arm7::hooks and lets Arm7::Run tell the bus. The checks beside the
ARM, NAOMICOMP_SOUND_SHADOW, keep the interpreter.)

A fault the forced hand-backs found (2026-12-27): the C++ driver marks two kinds of instruction, the main loop's calls and
the FIQ's return, and `Run` tells the bus of a marked one once, before it runs. That it had been told was a yes or no, cleared
by the translation at its stops, which are the main loop's calls only. When a sample ended with the ARM right at the FIQ's
return, the yes was left standing, and the next main-loop call was run past: the ARM did one task more than it had been
handed. Rare: Typing of the Dead with every 50th task handed back parted from the interpreter at frame 1421 (6,143 pieces of
work for 6,142), `cvs2mf` never in 6,000 frames, and the ARM alone never, as nothing stops
it there. Now the address of the instruction told of is kept, so it can only ever excuse that instruction. The ARM alone
proves the translation; only the forced hand-backs prove the stops. `tools/check_sound.sh` does both for these games.

**How.** game.cfg names the driver (`sound_driver`; `c++` and the driver's hash for those section 6's runs). `tools/translate_sound.sh` runs the
game until it lets the ARM go with that driver, takes sound RAM as it is then (the player's own set: nothing of it is
committed), and `tools/translate_arm.py` makes C++ of it in work/<id>/sound: the code reached from the vectors through
branches, stored return addresses, tables and pointers, and what between those reads as a routine. Each instruction is the interpreter's own (machine/arm7_ops.h) with
its word as a constant, so what it does and how long it takes cannot differ; it runs only while sound RAM holds that word,
so a driver uploaded over another, or changed, is never mistaken. The ARM's state is where it was: save states are the
same bytes, and one made with the interpreter goes on with the translation. `tools/translate_all.sh` builds no game whose driver is not
translated (`REQUIRE_NATIVE`).

**The proof.** `GAME=<id> tools/check_sound.sh ROMS` plays the same frames interpreted (NAOMICOMP_ARM_INTERPRET=1) and
translated: sound RAM, the AICA and its ARM whole, and the samples must be the same after every frame, and 99.9 % of the
ARM's instructions translated. All 26 games, attract mode and random play, 1,600 to 4,000 frames each: every frame the
same, 100 % translated. (Doa2m's runs had little sound in them: 173 different frames of it in 2,600.) With Ikaruga: a saved state
taken and gone on from, rollback of 4 frames after every frame, and the custom soundtrack's silenced music: the same.
The ARM alone, the driver waiting for commands: 0.20 s for a minute of sound, 0.47 s interpreted.

**What the interpreter still does.** Nothing of the ARM's in any game checked. The work section 6's driver hands back (seen in
vf4, pstone2, cspike and totd) runs translated since 2026-12-27: all nine games, 6,000 frames each, with the ARM alone and
with every 50th task handed back by force, the same as the interpreter at every frame and 0 instructions interpreted. Only the
checks beside the ARM (NAOMICOMP_SOUND_SHADOW) interpret it, on purpose. Since 2026-12-29 tools/check_sound.sh does that check
first: the C++ beside the ARM, piece by piece. (The lookup above passed the other two, which compare the ARM with itself.)
