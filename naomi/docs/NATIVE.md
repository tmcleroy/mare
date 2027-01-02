# Going native

What the toolkit still runs as a model of the board, and the plan to replace each part with native code, shared by
every game. The old paths stay as a reference build for checks (as satrecomp's `make ref`).

## Where things stand (2026-11-04)

| Part | Now | Native target |
| --- | --- | --- |
| Game's SH-4 code | Translated to C++: since 2026-11-04 the common instructions (60 of them, most of the code) as plain C++ with registers and constants worked out (`c.R[3] = c.Read32(c.R[4] + 8u);`), the rest as calls to sh4_ops.h; cycles counted, merged per run of instructions; the interpreter runs what was not recorded. **Coverage grown 2026-11-05** (tools/explore.sh, after cps2recomp's `make explore`): the recorder keeps each version of the code at an address (both games load code over other code: CvS2's RLE decoder at 0x0C038CD8, MvC2's at 0x0C02A790, were run by the interpreter for that alone) and the dispatcher takes the version RAM holds; recordings come from training sessions, games against the computer and two-player games driven by random play (sticks, buttons, specials' and supers' motions, assists, grooves) with random characters and stages, the attract loop, the test menu and the checks' recipes. Over the recipes the interpreter went from 1.51M of 290M blocks (0.52%) to none in MvC2 and from 5.27M of 214M (2.46%) to 51 in CvS2; over check.sh's 1,600 frames from 25,463 (MvC2) and 898,687 (CvS2) to none; over three held-out 15,000-frame random games each (seeds not recorded) from 1.85% to 0.0025% (MvC2: 75.8M to 101K of 4.09B) and from 1.32% to 0.019% (CvS2: 45.0M to 649K of 3.41B). What is left is characters' code (MvC2 0x0C06-0x0C13, CvS2 0x0C05-0x0C08) for characters no recording has picked. NAOMICOMP_INTERPRETED=FILE lists it; following the code statically from the recorded blocks (--record-static, translate.py --found) would cover only 1-3% of it, so is off | Instructions inlined, registers held in locals within a block, cycles counted only where timing needs them; the interpreter a counted, rare fallback |
| NAOMI BIOS | **Not used since 2026-11-04**: the board starts in C++ (machine/boot.cpp: the program loaded as the cart's header lists it, the registers as the BIOS hands over, the BIOS's few RAM blocks written), its interrupt entry and the eight library calls the games make are C++ (runtime/hle_bios); naomi.zip (or .7z) is not needed. The real BIOS boots only for checks (NAOMICOMP_BIOS_BOOT=1); NAOMICOMP_NO_BIOS=1 leaves out the BIOS files a full set holds, to check a game as a player without them has it | Boot in C++ (the game's program loaded straight into RAM, the board set up as the BIOS leaves it) and the services the game calls written in C++ |
| I/O (MIE, JVS) | **Native since 2026-11-04**: machine/mie_native answers the maple requests in C++ with the JVS board behind it (no Z80, no firmware); checked against the firmware reply by reply (NAOMICOMP_MIE_SHADOW), the firmware kept for that (NAOMICOMP_MIE_FIRMWARE=1) | (done; the EEPROMs already save as files) |
| Sound | **Native since 2026-11-04**: the games' ARM7 sound driver (Sega AM2's AICA driver, 1.76 in MvC2, 1.78f in CvS2) is C++ (machine/aica_driver*: docs/SOUND.md section 6), running on the ARM's clock and driving the AICA model (caique-rtl's) through the ARM's addresses; recognised by a hash of the upload. **The other games' drivers are translated since 2026-12-27** (12 of them, 26 games: tools/translate_arm.py, docs/SOUND.md section 8). The few paths the games never use that are not written (MIDI, the ports, mono/legato and portamento, stereo samples' second voices, shared samples, other exclusive groups) are handed to the ARM interpreter a task at a time, from its main loop's call with the registers known there (proved by rewriting the ARM's registers mid-run with no change to sound or game, and by forced hand-backs checked against the C++); the controllers, modulations, random pitch, voice stealing over the limit, the A0-A3 system and stream commands, the copy and pause tasks were written since, each driven directly with --sound-probe and checked beside the ARM. Checked against the ARM piece of work by piece of work (NAOMICOMP_SOUND_SHADOW=1): over MvC2's and CvS2's recipes run on into fights, 4.5 million pieces of work and 2.5 million register writes, none differ; in its place the sound is the ARM's to 0.02 dB, the same sample for sample a few samples apart; the ARM kept for that (NAOMICOMP_SOUND_ARM=1) | (done; the AICA model stays, as cps2recomp kept its QSound model: since 2026-12-05 caique-rtl's, measured on a Dreamcast, docs/ACCURACY.md) |
| Video | **Taken from the games' graphics library since 2026-11-04** (docs/VIDEO.md, level 1): Kamui2's register write, copy, clear and DMA queue routines and the store-queue stream to the TA give each frame (its scene, textures in video memory, palette and render state) without the PowerVR model's registers or TA; read into triangles (video/ta_scene.h) and drawn on SDL_GPU. Checked against the model at every render (NAOMICOMP_VIDEO_SHADOW): none differ over both games' recipes; **the PowerVR model out of the default path** since 2026-11-04: a small native part (video/native_board: the PVR register file, the TA's list-end interrupts from each packet's control word, Kamui's render-end wait loop run in C++) supplies what the game sees, video memory is the native frame's; the model runs only with NAOMICOMP_VIDEO_MODEL=1, beside it under the shadow (interrupts, every register read: none differ), and for the BIOS's own screens (the two take turns at a scene's start). Frame hashes the same either way. **Level 2 since 2026-11-04** (docs/VIDEO.md): the library's calls in the game's terms (NL's sprite put, NLSPRITE's quads, NL's model draws, the texture loader, slot reloads and palettes), each found in the words of the scene it made and checked against level 1 (NAOMICOMP_VIDEO_L2: none differ over both recipes); put on only while used. **Widescreen** is drawn from them (the stage past the board's edges in fights, the HUD moved to the edges by layer) | More features from level 2: sprites and text at the output resolution; widescreen's play (the camera and walls) |
| Files | **Native since 2026-11-04** (docs/FILES.md): both games read every file through the NAOMI library's cart routines (DMA; MvC2 also its M1 variant for six compressed files; PIO for each music stream's 64-byte header); those routines are C++ (machine/files.cpp), recognised by CRC, the bytes copied straight from the cart's image into RAM or sound RAM with the board's registers, the CPU's registers, the stack, the cycle count and the DMA's end as the routine leaves them (the game's own wait loop then sees the DMA end when the model's would). MvC2's M1 files are decoded at load from the game's own file table; CvS2's DIMM side (the GD-ROM file read by sectors and DES-deciphered) always was done at load. Checked against the register path read by read (NAOMICOMP_FILES_SHADOW=1): MvC2 216, CvS2 243 reads compared over the recipes, none differ; frame hashes the same either way; the register path kept (NAOMICOMP_FILES_REGISTERS=1) and used where the C++ cannot be exact (a read the CPU would stop inside, or one waiting on a running DMA: 3 and 6 in the recipes) | (done for these games; a load that takes no time would change the frame timing; GD-ROM drive reads during play: used by neither) |

The other toolkits for comparison: cps2recomp translates the 68000 and replaced the Z80 QSound driver with a C++
one (sound/driver.cpp); satrecomp replaced the Saturn BIOS with C++ services (runtime/hle_bios.cpp) but still
interprets the 68000 sound driver; both draw from the video hardware's state.

## The BIOS, as MvC2 uses it after boot

Found by noting every entry into BIOS code (RAM 0x0C000000-0x0C021000) from game code after the game's first
instruction (0x0C021000) ran, over 6000 frames:

- **Services**: the game stores the BIOS's function table address (0xAC018000) at 0x0C345180 and calls entries by
  offset through small stubs (0x0C1F7F20, 0x0C1F7F30, ...). The table at 0x0C018000 has 22 entries (0x0C018374 ...
  0x0C019AD8). MvC2 called: +0x10 (0x0C018436), +0x18 (0x0C01862C), +0x1C (0x0C0185DC), +0x20 (0x0C01874E), +0x24
  (0x0C018E4C), +0x28 (0x0C0183A4: copies 20 bytes from 0x0C01F100), +0x2C (0x0C0183BC: copies 68 bytes from
  0x0C01F000), +0x34 (0x0C01840A).
- **Interrupts**: VBR stays at the BIOS's 0x0C000000. Its handler (0x0C000600 → 0x0C001CBA → 0x0C001D50) saves the
  context, reads INTEVT (0xFF000028) and dispatches to the handlers the game registered.

Its interrupt entry is C++ since 2026-11-04 (runtime/hle_bios: SH4 native calls at an address; on once the game's code
starts, the BIOS's own code before; NAOMICOMP_BIOS_KERNEL=1 keeps the BIOS's): MvC2 and CvS2 play into fights, MvC2's
sound the same sample for sample for the first 30 s (then small timing differences).

The eight library entries the games call (the coin and credit library, docs/BIOS.md) are C++ too since
2026-11-04 (runtime/hle_bios.cpp), at the BIOS's addresses. Beside the BIOS's code (NAOMICOMP_BIOS_SHADOW=1: the C++
runs on the side, the BIOS's code runs, and the memory they touch and r0 are compared) over MvC2 (three coins, Start,
play) and CvS2 (three coins, Start): 3,000+ calls each, none differ. The DIMM hook inside +0x24 is left out (inert on
these carts).

Next: what each called service does (disassemble, then watch arguments and results), what the BIOS leaves in RAM
and in the on-chip and Holly registers at the jump to 0x0C021000, then a C++ boot plus services checked against a
real-BIOS run frame by frame from the jump on.

## The I/O board (MIE) as the game and BIOS use it

Logged whole with `NAOMICOMP_LOG_MAPLE=file` (maple requests `C`, replies `R`, and the JVS messages the firmware
sends and gets back `J`), MvC2 from boot into play. Everything goes to maple port A, to the MIE:

| Maple command | Reply | What |
| --- | --- | --- |
| 0x01 device info | 0x05 / 0xFC-0xFD | standard maple (ports with nothing: no reply) |
| 0x03 reset | 0x07 | |
| 0x82 | 0x83 | the MIE's ID: "315-6149 COPYRIGHT SEGA ENTERPRISES,LTD. 1998" |
| 0x80 address + 6 words | 0x81 address, low byte a checksum | code uploaded into the MIE's RAM (the BIOS's own firmware patch), 24 bytes at a time |
| 0x86 + subcommand | 0x87 | the MIE's own requests, below |

0x86 subcommands (low byte of the first data word):

| Sub | Reply | What |
| --- | --- | --- |
| 0x01 | 2 | version |
| 0x03 | 128 bytes | the MIE's 93C46 (the game's settings) |
| 0x0B | the written words | write 16 bytes of it (offset in the first word) |
| 0x13 | | sets the periodic JVS request (MvC2: 20 02 02, 21 02, 22 08: switches for 2 players, 2 coin slots, 8 analog channels) |
| 0x15 | status block + the last JVS reply | the poll the game makes every frame (below) |
| 0x17 | 0x8C0018 / 0x8E0018 | sends one JVS packet (FF 03 F0 D9: reset all; 01 02 10: ID; F1: set address) |
| 0x21, 0x27 | 0x8E0018 / 0x8E0026 | start the periodic request |
| 0x31 | a changing word | status (a timer?) |
| 0x33 | as 0x15's | the poll, then the periodic request sent for the next one; a JVS message of its own (byte 6 the board, 7 the count, then the bytes) goes before it, joined (Lupin the Third: The Shooting's lamps, every frame: 32 01 00) |

The 0x15 reply: `FFFFFF16`, `FFFFFFxx` (a flag: 01 after a coin), 0, 0, `xx8E0000` (01: the JVS board answered,
FF: it did not), then `00 len E0 ...`: the JVS reply packet as on the wire (E0, address, length, status, reports,
checksum), padded to words.

Done: machine/mie_native.cpp. Beside the firmware (NAOMICOMP_MIE_SHADOW=1) over boot, attract, two coins, Start, play
and the board's test and service switches, no reply differs, except: the firmware's "send again" (0xFC) while it
works (the C++ one is never busy), its name's last word (whatever its buffer held), and 0x31's changing word (a
measurement; a constant here). The board's own switches are the poll's second word, third byte (test 0x10, service
0x20, low when pressed); the coin flag rises on the fourth poll after the JVS reply shows the new count, for six.

Crazy Taxi uploads its own, older program into the MIE in place of the one the BIOS's library uploads (told apart by a
hash of the bytes uploaded, `kOwnPrograms`), and it numbers the requests differently; logged from the firmware running
it (NAOMICOMP_MIE_FIRMWARE=1 NAOMICOMP_LOG_MAPLE=file), and the same reply for reply over its boot, attract, coins and
play (6,000 compared):

| Sub | Reply | What |
| --- | --- | --- |
| 0x13 | `00xxtt18` (xx: status before, tt: byte 5) | sends one JVS packet: a tag (byte 5), destination, count, the bytes; once a periodic request is set, its reply is not what the poll gives |
| 0x17 | `00LL xx19` | sets the periodic request (destination, length, the request) |
| 0x19 | `008E0018` | sends the periodic request |
| 0x21 | as 0x13 | one packet with the periodic request after it, as one message (a coin taken: 30 01 00 01 20 02 02 ...) |
| 0x15 | as the BIOS's, `008Ebb00` (bb: byte 1) | the poll, then the reply's length and the reply as on the wire, with no 0 after it; no coin flag |
| 0x31 | 0 | status |

Its "are you done" (maple 0x01) is answered 0x05 once it runs. The game reads 8 analog channels (the wheel, the
accelerator and the brake: JvsInputs::analog, which the game's own code fills from the player's controls).

## Boot

The C++ boot (machine/boot.cpp) replaced the BIOS's on 2026-11-04: MvC2 and CvS2 go from power-on through attract,
coins, Start and select into fights, MvC2 with its music (the game loads its own sound driver). The values it sets
were captured with `--handoff` (the same for both games). The operator's test switch: the games reset the board, and the BIOS (found in the game's own zip in a non-merged set)
boots into its System Menu (tests, coin assignments, the game's test mode) as on the board; with no BIOS files the
switch does nothing useful. The function table's entries the games are not seen to call point at C++ that says when
one is called (HleBios::Unprovided; +0x48 would start the cart's test program).

The start is not shown until the game has a picture (port/main.cpp, `booting`; port/first_picture.h): black screens and
"Now loading", less than 2 % of the picture in another colour than its corner, are run as fast as the machine goes, unheard,
behind the loading screen, 2,400 frames at most. With "Straight to the title" turned off nothing is hidden: the
board's whole start is what the player asked for (not so in Trizeal, where it is off to begin with). The rule was made on 2026-11-04 to hide the BIOS's start-up, twelve seconds of checks
and screens, and ended at its jump to the game at 0x0C021000. The BIOS has not run since the C++ boot, and the games that
start elsewhere never came to that address: 3,000 frames of them were hidden, 24 seconds in The House of the Dead 2.

## The block list

What the translator works from is kept in git as `games/<id>/block_list/` (a file per 256 KB of addresses): each
block's address, its length in instructions and the first 12 hex digits of its code's SHA-256, `found` where the
recorder only followed the code to it. No code: the game's code runs from main RAM, loaded there from the cart (or the
GD-ROM through the DIMM board), so an address alone does not say which bytes. `tools/translate.sh` makes the block
database `tools/translate.py` reads (`work/<id>/blocks.txt`, address and code bytes, never committed) with
`naomi-headless --block-code LIST OUT`: the player's set is loaded and each block cut from RAM at its address, taken
only if its hash matches, from three points: the program as the C++ boot loads it (the cart header's 0x360 list), the
test program as the test switch loads it (0x3C0), and the BIOS's code as the BIOS boots the board (blocks recorded
with NAOMICOMP_BIOS_BOOT; needs naomi.zip, else those few thousand are left to the interpreter). On 2026-11-09 these
found all 51,805 MvC2 and 39,900 CvS2 blocks, the database the same byte for byte as the recordings merged, so the
generated C++ is too. What is recorded (`work/<id>/blocks-*.txt`: translate.sh's run, tools/explore.sh's, a work folder
from before the list) is added to the list by `tools/merge_blocks.py`, then removed; a block none of the three points
holds keeps its recording in work/ and is translated from it.

## Rollback's states, a page at a time

Online play's rollback, run-ahead, Early frame and the input-lag readout keep the game before a frame and put it back
(port/rollback.h). The board's state is 73 MB: main RAM (32 MB), sound RAM (8 MB), video memory (16 MB, and the native
video's own 16 MB) and some hundreds of KB besides. Copied whole, keeping it and putting it back took 3 to 4 ms each on
an M-series Mac under load, much longer on the Steam Deck, and a rollback of N frames keeps N of them.

Most of it does not change from one frame to the next. `NAOMICOMP_PAGE_TRACE=FROM` (naomi-headless) keeps the whole
state after each frame from that frame on and counts the 4 KB pages that differ: over a CvS2 training fight with random
play, main RAM changed 29 of its 8,192 pages a frame (47 over 8 frames), sound RAM 3 of 2,048, the native video's
memory 6 of 4,096, the board's video memory none.

So `rollback::State` keeps those four memories a page at a time (runtime/page_track.h). Each 4 KB page has a count that
every write to it moves on: video memory's are the counts the renderers' texture caches already used (Pvr::pageGen);
main RAM's and sound RAM's writes set a byte a page, folded into counts when a state is kept or put back. A state keeps
each page's count; kept again into the same State, only the pages whose counts moved are copied, and put back, only the
pages written since (their counts moved on again, so no other state takes them as its own). A training session's
round start (a whole board's state, kept for Start over, that rode along in every rollback state) is kept the same way:
its counts move on only when it is made again. Everything else in the state is written whole as before. Over 4,000 frames of a training fight with random play,
rolled back 4 frames after every frame (naomi-headless --rollback-test 4, NAOMICOMP_FULL_STATES=1 for the whole copies,
same machine, same run): CvS2 kept in 0.09 ms instead of 2.41 and put back in 0.19 ms instead of 2.40; MvC2 0.15
instead of 3.40 and 0.32 instead of 3.48 (the state is 146 MB with the round start).

The writes that mark their pages: the SH-4's (its stores, the store queue), DMA (SH4::NoteRamWrite), C++ that writes
RAM (Naomi::RamWrite: the games' features, pokes), the ARM's and the C++ sound driver's (Aica::Write8/32), the SH-4's
to sound RAM, the AICA's DMA and its DSP's ring buffer, every write to video memory (Touch), and on a NAOMI 2 the
CPU's and DMA's to the geometry chip's RAM (Naomi::Area2Write). Whatever writes one of these memories without marking
its page would be left behind by a rollback. NAOMICOMP_ROLLBACK_VERIFY=1 checks each state kept against the whole copy
and each put back against the state, and says the first page that differs (memory and offset) once;
NAOMICOMP_FULL_STATES=1 copies them whole, as before. A save state read counts every page as written. Rewind's states
are kept the same way (port/state_ring.h): the newest whole, and for each older one the pages written over since. So are the
moments a replay's viewer goes back to (port/kept_lately.h), one for every frame shown; the one kept for good every 120 frames is
copied by its pages too, and put together whole on the thread that packs it.
