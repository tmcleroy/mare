# Sega Model 2

**State, 2026-12-27: Virtua Fighter 2 runs translated code on all three processors, in a window (`make game GAME=vf2`). It
has a training mode, and has been through every stage, the ending and the test menu. It is in the collection since that evening;
nobody has played it by hand or listened to it yet.** That is `vf2`, version 2.1, on a
Model 2A-CRX board. [Picking it up again](#picking-it-up-again) says what is next. No other game of the board came before it was translated.

## Plan

1. The i960 interpreter and the board, up to the first picture (`mare-model2-headless`).
2. The TGP and the 68000 with the SCSP, up to a fight with sound.
3. Translators for all three processors by [ops](RECOMPILER.md): each instruction is the interpreter's own, with its bytes as
   constants. Exploring by random play, then `check-native`: a play no exploring had, every frame the same as the interpreter's,
   and at least 99 % of each processor's instructions translated.
4. A play of a whole fight, looked at.
5. The board's speed, held against captures of real ones (done, with what is left below).

| Processor | What it runs | Translated |
|---|---|---|
| i960KB, 25 MHz | The game, from ROM (none of it was seen to run from RAM) | 100.0000 % (at most 10 instructions in 780 million) |
| MB86234 ("TGP"), 50 MHz | 3,802 words of program the game uploads when it starts | 100 % |
| 68000, 11.29 MHz | The sound driver, from ROM | 100.0000 % |

The shares are of `make check-native GAME=vf2`: two plays of 4,000 frames by hands no exploring had (seeds 98 and 99, one player and
two, attract mode first), with work RAM, display list, picture, sound and clock the same as the interpreter's at every frame.
The 68000's figures in the table are from before 2026-12-27, when about a third of the rest was real: the one instruction it finishes before
it takes an interrupt, 0.2 % of its clocks. Translated code runs that too now, and none is interpreted; the other two thirds were the time
of entering interrupts, which is no instruction's and isn't counted any more.

Over more of the game, 13,000 frames each unless said, by hands no exploring had (but for the last two rows, whose presses are the
explorer's own):

| Play | i960 instructions interpreted | TGP | 68000 |
|---|---|---|---|
| Attract mode, 17,000 frames | 0 of 1,081 million | 0 | 99.39 % of cycles |
| One player to the ending and the names (seed 502, cannot lose) | 0 of 833 million | 0 | 99.36 % |
| One player, not helped (seed 612) | 0 of 710 million | 0 | 99.34 % |
| Two people, little health, stage after stage (seed 701) | 10 of 781 million | 0 | 99.34 % |
| Two people, full health (seed 903) | 4 of 722 million | 0 | 99.33 % |
| Test menu: memory test, 9,000 frames | 1 of 749 million | 0 | 99.46 % |
| Test menu: coin assignment, versus diagram | 0 of 469 million | 0 | 99.48 % |

The geometrizer (another MB86234 with a program of its own in the board's early versions) and the rasteriser are done as functions,
as in MAME: they are fixed parts of the board that the game drives with commands, not processors the game gives a program to.

## What there is to go by

| Source | Licence | Used for |
|---|---|---|
| MAME's `sega/model2*`, `cpu/i960`, `cpu/mb86233`, `segaic24`, `315_5649` | BSD-3-Clause | How the board works; parts of its code, listed in THIRD_PARTY_NOTICES.md |
| [sega-model2-mister](https://github.com/alphanu1/sega-model2-mister), branch `model2a`, commit 41146a6 (2026-11-25) | GPL-3.0-or-later | An FPGA core that runs this game. Its notes, and later something to compare with |
| [model2recomp](https://github.com/sp00nznet/model2recomp), commit 25515ef | MIT | Another recompilation runtime for the board (alpha). Not used so far |

**What the FPGA core can prove, and what it can't.** It was built and checked mostly against MAME, not against a real board. Its own
notes say that its i960 runs at 40 MHz, that the i960's wait states are not modelled (`m2_waitst.sv` is off for this game, and the
format of the wait state registers is inferred), and that its TGP is slower than the board's in places. Agreeing with it is evidence
about the logic of a part. It is **no evidence of the board's speed**. So the speed is held against captures of real boards instead
(below), and the core was not run.

## Time

| What | Clock |
|---|---|
| i960KB | 25 MHz (50 MHz crystal / 2) |
| TGP | 50 MHz |
| 68000 | 11.2896 MHz (45.1584 MHz / 4) |
| SCSP | 22.5792 MHz, 44,100 samples a second |
| UART between the two halves | 500 kHz, 31,250 bits a second |
| Pixels | 16 MHz, 656 x 424 in all, 496 x 384 seen: 57.52 pictures a second |

The pixel clock and the totals are the System 24 video chip's, which MAME itself notes "might not be exact". A real board's pictures
agree with them: over 20 seconds without a load the two stay within a frame of each other (below), so 57.52 is right to about 0.1 %.

## The i960's time

From Intel's *80960KB Programmer's Reference Manual* (270567-001, Appendix C) and *Hardware Designer's Reference Manual* (chapter 3), both
of March 1988. Translated and interpreted code count it alike, since both are `cpus/i960/one.h`.

- **Each instruction** takes its Appendix C time: a cycle more when neither operand is a literal and the second is not what the last
  instruction made; when the condition was set just before it is used; and for a multiplication by how many bits the first operand has. A
  branch overlaps the instruction before it. Where Intel gives a range or "typical", the typical or the middle is used. For the long
  floating-point ones Intel says 30 to 40 % either way.
- **The bus** takes a cycle for the address, one a word with its waits, and one to recover; four words at the most, not across 16 bytes.
  Three requests can be waiting and a fourth holds the processor. A store goes on alone. After a load the processor goes on until an
  instruction needs the register.
- **The instruction cache** has 32 lines of 16 bytes. A miss fills the line in order and what is wanted runs as it comes in. The next line
  is fetched ahead: Intel says that it "looks ahead", not how far.
- **Registers**: four sets, the one in use among them. A call that finds none free writes the oldest out, a return to one written out
  reads it back: four bursts either way.
- Not known, and guessed: how long it takes to enter an interrupt (a call's time here).

**The waits.** The game copies 14 words to 00E00000 as it starts: `04 02 42 02 01 02 10 10 20 10 10 10 10 10`. No document says what they mean.
The MiSTer core's author took them for one area each, in the order of `Machine::SetWaits`, and for a single bit whose *place* is the
number of waits, though an expert on Sega Rally had told them it is a plain number. The captures decide for the plain number: at each cut of
the opening the board is a frame late, so those frames (which took 85 to 99 % of a frame here with the other reading) must take more than
one, while fights that took 79 % must not. Only plain numbers do both. **One figure is fitted**: the data ROM's word would mean 32 waits,
which makes the load before the show's fight 7 to 9 frames too long; 5 fits (4 to 8 are within 2 frames). So the order of the areas may be
wrong in places. The areas with 16 waits matter little.

A fight now takes 72 % of a frame on average, 87 to 98 % in its heaviest tenth. The frames that take all of it are loads, and poses after a
knockout, where no picture is dropped.

## Beside captures of real boards

2026-12-27, by `tools/reference/model2/beside.py`: a capture is followed through and each moment's distance from ours counted in frames. The
same number all the way is the same speed. The videos are not kept here.

| Capture | What it is |
|---|---|
| youtube.com/watch?v=Vd369eVK7_Y | Version 2.1 on a Model 2A board, its owner says; twice through the show, 60 a second |
| youtube.com/watch?v=z0hV6ObNARs | "Sega Model 2a", an American version; twice through the show |
| youtube.com/watch?v=v1fw2TQN7uo | Version 2.1 on a real Model 2A-CRX, its owner says; 15 minutes of play |

Frames the board falls behind ours, from the show's first scene to the end of what could be followed, the title screens left out (they read
up to 12 frames off, below):

| Stretch | Waits by the bit's place | Now |
|---|---|---|
| First capture, first loop, 5 to 79 s (**fitted to this**) | 13.5 | 3.7 |
| First capture, second loop, 141 to 209 s | 12.5 | 3.9, and 6.5 in its last 3 seconds |
| Second capture, first loop, 26 to 84 s | 8.7 | 3.6 |
| Second capture, second loop, 164 to 228 s | 9.0 | 3.1 |

Again on the same day, with the timers put right (below), which adds work to every fight: 3.4, 4.8, 3.6 and 1.8 frames. The show's demonstration
fight then also runs nearer to the boards': one loop of the show is 294 and 283 frames shorter here than on the two of them, where it was some 1,070.

    vf2-headless --game games/vf2/game.cfg --roms ../model2-roms --frames 17000 --small ours.raw
    beside.py ours.raw Vd369eVK7_Y.mp4 --crop 996:718:142:2 --later -742 --from 4.6 --for 98
    beside.py ours.raw z0hV6ObNARs.mp4 --crop 976:720:156:0 --later 459 --from 24 --for 96

- **What is left**: about 3 frames in the first 25 seconds, at the opening's cuts. We are still a little fast there.
- **What it can't say**: the title pictures stand still, and their blinking line reads anything from 1 to 12 frames off. The fight behind
  the rankings goes its own way and ends the show at another moment, so the length of a whole loop can't be compared. The time from power on
  was not measured.
- **Does the board slow down in fights?** `repeats.py` on 400 seconds of the third capture: 35 repeated pictures out of turn, one here and
  one there, some of them perhaps the game's own pauses. So the board keeps its speed in a fight to about 0.2 %, and so do we. It also means
  that drawing did not hold the game up. Whether the board leaves polygons out of a heavy scene can't be seen this way.
- **A capture that does not fit**: youtube.com/watch?v=go7Sf1lwgxo, also said to be a board, has 1,160 repeated pictures in 367 moving
  seconds where its rates explain 835, 42 of them out of turn. Whether the other 283 come from the capturing or from the board was not found
  out, so "no slowdown in fights" rests on the third capture alone.
- **Brightness: not settled by measuring, chosen by eye** (2026-12-28: the second capture's, 1.2 x MAME's curve + 15, black staying black). Where the picture is even (no edges), against MAME's curve of 0 to 255:

  | Capture | Green there | Red there |
  |---|---|---|
  | Vd369eVK7_Y | 1.06 x ours + 11 | 1.15 x ours - 10 |
  | z0hV6ObNARs | 1.24 x ours + 14 | 1.21 x ours + 18 |
  | go7Sf1lwgxo (a whole game, below) | about 0.9 x ours + 27 | - |

  Three boards, three answers, with ours among them. Each board could also be set: DISPLAY TYPE in the test menu's Game assignment is PROJECTOR
  as the game comes (each colour's bias 64, gain 37) or C.R.T. (117 and 34), and the Display test sets both by hand. No capture says how its board
  was set, and what the capturing did to black and white can't be told from that. C.R.T. through our curve makes dark cloth grey beside black
  shadows, which no capture shows. So it is the game's own first setting with MAME's curve, (level - 64) x 255 / 191, whose black is that
  setting's bias, made as bright as the second capture. A board's output measured with its setting known would settle it.

## No slowdown to take off

2026-12-28, by `tools/reference/model2/slowdown.py`, for the row Slowdown (docs/SLOWDOWN.md): what would "Off" do for Virtua Fighter 2? Measured
against a build where every i960 instruction takes one cycle and no wait, bus or cache is counted, the most that could be taken off.
**So the row is not shown for it.**

- **A fight loses no step.** 10,543 frames of fights (one player through the game as Jacky, and two people): no picture shown twice. The
  game's work ran past the blank in 65 of them, and was done before it cost a picture. After a knockout it is late in 36 frames of a hundred
  (775 of 2,180), again with no picture twice. As a round is called, 2 pictures of 636 came twice.
- **Loads do get shorter**: a stage's took 861 frames in all in Jacky's first 14,000, and 369 without the board's time.
- **What counting the time costs**, on an M4 busy with other work, in fights, the quickest of four runs at each frame, drawn by one thread:

  | | Median | 95 in a hundred | Without the picture |
  |---|---|---|---|
  | As the board | 8.83 ms | 12.20 ms | 3.04 and 4.55 ms |
  | One cycle an instruction | 8.62 | 12.26 | 2.88 and 4.34 |
  | The board's time, the wait for the blank passed over | 8.81 | 12.31 | 2.92 and 4.53 |
  | Both | 7.79 | 11.15 | 2.18 and 3.56 |

  By itself it saves next to nothing: the frame is over sooner, and the game waits longer for the blank, which has to be run too. With the wait
  passed over as well it is 1 ms of 9 to 12, for a second translation of the whole program in the app. Drawing is two thirds of a frame, so a
  slow machine gains more from Internal resolution.
- **Passing over the wait alone** saves 0.1 ms and changes the game's memory from frame 503 on (the cycle an interrupt comes at): not taken.
- **Not measured**: a slow machine, and whether sound, or the show's fights (which go another way without the board's time), stay right.

## The timers

The four timers at 00F00000 count down at 25 MHz. **A load of two words from one gives that timer twice, not the next one.** The game shows
it: each of its twelve reads is an `ldl`, and those looked at use the second word only. It writes 00F00004, later loads two words from 00F00004, and takes the
*second* from what it wrote. It starts 00F00008 again at every vertical blank and reads how far the frame has come the same way. (Why it reads
twice is not known; perhaps the first word is not settled.)

Until 2026-12-27 the second word here was the next timer. The game keeps swinging parts (Jacky's hair, Sarah's ponytail, Lion's braces, the ends
of Kage's belt) for the end of a frame, and leaves a fighter's out when the time so far and what they took last come to more than 17,000 of a
frame's 17,384 microseconds (00065838; 00500164 counts them). With the wrong timer they flickered through most fights, about 140 polygons
of 1,500 there in one frame and gone in the next. No check could show it, since translated and interpreted code read the same wrong word: it was
seen beside a capture. Now they are left out 45 times in a whole one-player game.

By the game's own clock the work of a frame in a fight takes 85 % of it on average, 88 % in its heaviest tenth (seed 903, 5,914 frames).

## Every stage beside a real board

2026-12-27, by `tools/reference/model2/stages.py`. The capture is youtube.com/watch?v=go7Sf1lwgxo: Jacky's whole one-player game on a real
board, its owner says, in the English version. Ours is the play `jacky` of `games/vf2/plays.txt`. Each round begins with the same view, so
that moment was found in the capture for all eleven stages Jacky meets, and the pairs were looked at side by side at 992 x 768.

| Stage | Alike (62 x 48, under the health bars) | | Stage | Alike |
|---|---|---|---|---|
| Lau | 0.976 | | Kage | 0.939 |
| Sarah, the street | 0.952 | | Jacky | 0.973 |
| Shun | 0.978 | | Wolf | 0.954 |
| Pai | 0.953 | | Akira | 0.961 |
| Lion | 0.936 | | Dural | 0.974 |
| Jeffry | 0.969 | | | |

- **The same**: the scenery and its textures, the fighters and their clothes, shadows, the reflections on Dural's floor, the fence and its
  holes, the mesh behind the names, the letters, the view.
- **Found and fixed**: the swinging parts (above).
- **Different: the brightness.** The capture is lighter in the middle: in green, 32 to 63 here is 61 to 79 there on average,
  64 to 95 is 86 to 110, and 128 to 159 is 134 to 179.
  Other captures say otherwise (above), so it stays as it is until a board's output is measured.
- **Sarah has two stages.** Jacky meets her in a street with a fence, the nine others in a ruin with lightning. The real boards do the same: this
  capture has the street, and v1fw2TQN7uo, played with Dural, the ruin. COUNTRY in the test menu does not change it.
- Credits, name entry, ranking and game over are there in the same order as in both captures, and were looked at in small pictures only.
- Two people fight on eleven stages: each match is on the next one, and the last is Dural's ruins by daylight. No capture of that one was found.
- What this can't show: anything smaller than what a compressed video keeps, and moving things frame by frame.

## The sound beside real boards

2026-12-27, by `tools/reference/model2/tempo.py` (the music of the show) and `stages.py sound` (fights). **Nobody has listened.**

- **Tempo, found and fixed.** The music ran 1.7 % fast. The sound chip's timer raised its interrupt one tick early (at the count of FF, not when it
  overflows), and the 68000 waited for the sound RAM, which is MAME's guess. With both put right the music keeps the two boards' tempo:

  | | Slides against the boards by |
  |---|---|
  | Before | +17 ms a second |
  | The timer put right | -3.25 ms |
  | And no wait on the sound RAM | 0, give or take 0.25 ms |

  The author of the MiSTer core found the same timer period, 51 samples for the value VF2 writes, on a Sega Rally cabinet. ST-V has the
  same chip and still has the old way (`timersOverflow`): it is likely wrong there too, and no board was held against it.
- **Levels in the show**: within 1.7 dB of Vd369eVK7_Y in every band from 30 Hz to 14 kHz in the first loop and 2.6 dB in the second. Beside
  z0hV6ObNARs ours is 5.6 to 7.3 dB louder in every band: its recording's own level. Loud and soft go together 0.76 to 0.99.
- **Where one sound plays alone** the waveforms agree up to 0.99 to 1.00.
- **In fights** the moves are not the same, so only levels can be compared, over ten seconds of each stage: within about 3 dB up to 9 kHz on
  most stages (up to 6 on Kage's and Jacky's), and 1 to 5 dB more than the capture above 9 kHz (8 on Akira's, 12 on Dural's). It is not known whether that is
  the video's compression, which cuts there, or ours. The round's first second, announcer over music, agrees 0.1 to 0.54.
- **Only a person can judge**: whether voices and hits sound clean and in the right place, whether any click, hang or go missing, whether the balance
  of music, voices and hits is right, and whether the top end is too bright.

## The i960's memory

| Address | What |
|---|---|
| 00000000-001FFFFF | Program ROM |
| 00200000-0023FFFF | RAM (2A) |
| 00500000-005FFFFF | Work RAM, 1 MB |
| 00800000-00803FFF | Geometrizer: addresses and pushed commands |
| 00804000-00807FFF | Geometrizer: its program, or the command FIFO |
| 00880000-00883FFF | TGP: function port (the address is the function) |
| 00884000-00887FFF | TGP: FIFO, both ways, 8 words each |
| 00900000-0091FFFF | Buffer RAM, the display list (mirrored by 60000) |
| 00980000 | TGP control: bit 31 set loads its program, clear starts it |
| 00980004 | FIFO status |
| 00980008 | Geometrizer control |
| 0098000C | Video control: field, 30 or 60 Hz |
| 00980030-0098003F | The TGP's identity |
| 00E00000-00E00037 | Wait states, a word an area ("The i960's time") |
| 00E80000, 00E80004 | Interrupt requests, interrupt enables |
| 00F00000-00F0000F | Four timers, 25 MHz, counting down |
| 01000000-0100FFFF | Tile maps |
| 01040000, 01060000 | Where the picture starts, across and down |
| 01080000-010FFFFF | Tile patterns |
| 01800000-01803FFF | Palette |
| 01810000-0181BFFF | Colour translation |
| 0181C000 | Z clip |
| 01C00000-01C0001F | 315-5649: controls, switches, the 93C46 EEPROM's lines |
| 01C80000 | UART to the sound board |
| 01D00000-01D03FFF | Battery-backed RAM |
| 02000000-03FFFFFF | Data ROM (again at 06000000) |
| 10000000-101FFFFF | Render mode |
| 11600000, 11680000 | Frame buffers |
| 12000000-125FFFFF | Texture RAM, two halves |
| 12800000-1281FFFF | "Luma" RAM, a byte at every fourth address |

Interrupts by request bit: 0 the vertical blank (IRQ0), 1 (IRQ1), 2 to 5 the timers (IRQ2), 10 the UART (IRQ3).

A read of the TGP's empty FIFO, or a write to a full one, holds the i960 until the TGP has answered. Loads and stores of several
words step through addresses, but not at the FIFO at 00884000 nor at the timers, where every word goes to the same place.

## The 68000's memory

| Address | What |
|---|---|
| 000000-07FFFF | Sound RAM |
| 100000-100FFF | SCSP |
| 600000-67FFFF | Program ROM |
| 800000-9FFFFF | Samples |
| A00000-DFFFFF | Samples from 200000 on |
| E00000-FFFFFF | Samples from 600000 on |

The game's commands come over the UART into the SCSP's MIDI input. At reset the first 16 bytes of the program ROM are what the 68000
reads its vectors from.

## Translating it

`make explore GAME=vf2` plays the game with six or eight hands that press at random, and then the plays of `games/vf2/plays.txt`: each of the ten
characters through to the ending, every item of the test menu, two people from stage to stage, and attract mode (`tools/explore_model2.sh`). Then:

- `translators/i960`: 49,603 instructions in pieces of 4 KB. Found from what ran, along the branches and into the routines called.
  `synmovq`, `modpc` and calls may lead anywhere: the start-up sends the processor a message that has it begin again elsewhere.
- `translators/mb86233`: all 3,802 words, in pieces of 64 (with 256 the compiler took six minutes for them, not one). The program is
  compared with the translated one each time the game lets the TGP go.
- `translators/ops`: the 68000's 1,859 instructions, as the other boards' sound programs.

The program ROM is compared with the translated words when the board is made: another version of the game is interpreted.

## Input lag

Where a press goes, traced in fights on 2026-12-27 (a frame is 17.38 ms):

| When | What happens |
| --- | --- |
| 0.02 to 0.03 ms into the frame | The game reads the switches, in the vertical blank's interrupt; the front end reads the keys and pads at that moment |
| to 13.5 to 15.7 ms (400 frames) | The game moves the fighters, sends the TGP its sums and writes the display list, and says it is finished: once in every frame of 6,000 |
| two frames later | That list's polygons are shown, as on the board ([next section](#from-the-finished-list-to-the-screen)) |

How soon the list has the press, counted by playing on from one moment with it and without: 500 presses in four fights between other pairs,
played by made-up hands, six frames each.

| Press | In that frame's list | One later | Two to five later | Not in six frames (the fighter was busy) |
| --- | --- | --- | --- | --- |
| The stick, four ways | 66 | 3 | 10 | 205 |
| Guard | 22 | 4 | 5 | 41 |
| Punch, Kick | 3 | 46 | 10 | 85 |

Punch and Kick are a frame later by the game's own rule: its memory has the press at once, and the attack begins with the next frame. On the
screen characters are chosen on, a press shows one frame later too.

| | The stick and Guard | Punch and Kick | The input lag readout, which looks at the stick |
| --- | --- | --- | --- |
| As shipped (since 2026-12-28), and the board | 3 frames | 4 | GAME 3F |
| Draw at once (all there was until then) | 1 | 2 | GAME 1F |

The board's row is worked out from its pictures' delay. **No button was timed on a board.**

- **Draw at once** (Input latency, off as shipped) shows the list sent last, over the maps as they are. The backdrop is then three frames behind
  when the camera turns, and a texture sent for the new list now and then isn't there yet: both are faults the board doesn't have.
- **Run-ahead** can take the same two frames off, by running two frames more each time, and keeps the backdrop in step. The readout finds the 3
  frames, so it hides two at the most.
- **One frame less** isn't offered: it was not asked for, and Draw at once has all there is.
- **Newest controls** has nothing to do: the game reads the switches themselves, as the frame begins.
- **Early frame** works with this as it does in the other games (looked at 2026-12-28, scripted presses in real time): a press starts the next
  frame up to a frame sooner, so what the list brings comes that much sooner too, still in step with its backdrop. With presses of one control the
  game was the same in every frame. With two pressed a frame apart the frame is run again with both, and an ordinary run given the same controls (its
  replay) has the same states and pictures, by default and with Draw at once. Online with it on one side only, the same at 69 seconds, 1,775 frames
  started early. How much sooner a press shows was not measured, nor was it tried in a window or by hand.

All of it is only what is shown. The game, its states, replays and online play are the same with any of them (checks: below).

**A moment put back shows its own picture** since 2026-12-27. Rewind, the practice point and a loaded state used to leave the picture that was on
the screen until the game ran on: of 87 steps back in a fight 86 showed the wrong one, and now none does, in software and with Metal, at 2x too.
The picture is made again from the state when it is asked for, so a rollback pays nothing. `make check-game`'s state check compares it.

## From the finished list to the screen

Read and measured on 2026-12-27, and since 2026-12-28 what this model does: what happens on the board after the game says a list is finished (the
write to 00803008). Here
F is the frame that write is in, and F+1 the picture that follows F's end.

| Source | The list is on the screen in | How sure |
| --- | --- | --- |
| This model until 2026-12-28, and with Draw at once | F+1 | It is gone through and drawn as F ends. A simplification taken over from MAME, not a finding |
| **This model now** | **F+3** | From the two rows at the end and the captures below |
| MAME 2db63a4, `model2.cpp`, `model2_v.cpp` | F+1 | Its own simplification: `screen_vblank` goes through the list at once, and it is drawn as that blank ends. Its notes, from Sega's Model 2B-CRX manual, say the renderer is "a double-buffered device" that turns pages or works in one buffer: that is not modelled. The manual itself was not found |
| The MiSTer core 41146a6, as built | F+3 | `m2_geo.sv` walks the list from the blank after it, `m2_raster3d.sv` starts to draw at the next, and shows a whole picture at the one after. Its author says that is what this design needs; it was not measured on a board |
| The same author on the board (R826, `docs/model2a-design-study.md`) | F+2, in Daytona USA | Inferred from the game: Daytona writes its backdrop's scroll for the list of two steps before. In MAME the 3D's movement leads the backdrop's by one frame (correlation 0.98 to 0.99). Never seen on a board, and holding the 3D back a frame did not cure the jerk they were after |
| **Virtua Fighter 2's own code** | **F+3** | Below. What the game expects, and what two boards show |

**What the game's code says.** Each step runs its tasks in a fixed order. `fa_camera` (0001D320) moves the camera, makes its matrix from the angles
at +24 and +26 (0001D990), and sends most of the list; the step then ends with the flip (00002EDC). So a list and the camera's angles just before a blank belong
together. The blank's interrupt (00000BC4) calls 00024534, which hands the angles on through two places in RAM: the scroll it writes to the
backdrop (0100A004, 0100A00C) is from 00503010, that gets what was in 0050300C, and only that gets the angles of now. The scroll written at a blank is
of the camera two blanks before. The backdrop and the polygons turn together only if the list, too, is on the screen two blanks after
the first it could be: F+3. One frame for the geometry, one to draw, then shown, would be just that. The game also goes round four list buffers
(00900000, 00908000, 00910000, 00918000), where Daytona has two.

**Held against two real boards** (2026-12-27, `tools/reference/model2/backdrop.py` and `layers.cpp`). Our show was taken apart into stage and
backdrop, and for each picture of a capture the frame of ours with the same stage and the one with the same backdrop were found, each
alone. The backdrop must be 1 frame ahead of our pairing for F+1, 2 for F+2, 3 for F+3. Where the camera moves:

| Capture | Stretches of 4.6 to 9 s | Pictures | 3 | 2 | Anything else |
| --- | --- | --- | --- | --- | --- |
| Vd369eVK7_Y | 4 | 616 | 563 | 41 | 12 |
| z0hV6ObNARs | 3 | 760 | 730 | 20 | 10 |

**So it is F+3: the board shows a list two frames later than this model.** 94 % of the pictures say 3 and no stretch says anything else.
Made-up captures of ours with the backdrop 0, 1, 2 and 3 frames ahead, encoded as hard as the real ones, were read right in every one of
their 69 pictures.

- **Are they boards?** Their owners say so ("arcade PCB", "Real HW"); nothing in the pictures proves it. Two people's captures, one of a free play
  board, give the same answer, and MAME's code would give 2.
- **How clear are they?** 1280 x 720 at 60 a second, compressed to about 3 Mbit/s: soft, but the backdrop moves 2 pixels of ours a frame in the
  slowest stretch and 38 in the fastest. The likeness at 3 is well above that at 2 and 4.
- One stretch first said 2 (90 of 168). The place of the picture in the video had been found wrong there, 715 lines high where the other
  two stretches gave 725 to 727; started from theirs it fits better (0.89 against 0.81) and says 3.
- At a cut the first capture shows one frame of the new stage with a backdrop that is neither the old nor the new one; ours shows three
  frames of the old. Likely the interrupt's copying of the map, still going on while the board shows it: we show the maps as a frame ends, and can't.
- A frame's delay in the maps too would not be seen here, and would make the board later still. Nor was a button's lag measured.

**What the model does since 2026-12-28** (`Machine::DrawPicture`, `Machine::LookAhead`, `Video::Hold`). The polygons of the last three lists are
kept, and the picture made as a frame ends has those of two frames before. The maps under and over them are the ones the board has as that picture's
first line begins: the next blank's interrupt writes the scroll about 0.2 ms after the blank begins, and at cuts whole maps until 1.6 ms and
later; the first line comes after 40 lines, 1.64 ms. So the machine is run on that far, drawn, and put back exactly. The two lists that
wait are a part of a state, after the rest of it. A state from before has none, and shows its last list until two more have come.

**The same two captures again, held against that** (2026-12-28, the same stretches; 0 is in step):

| Capture | Pictures with the camera moving | In step | One frame out | Anything else |
| --- | --- | --- | --- | --- |
| Vd369eVK7_Y | 619 | 563 | 45 | 11 |
| z0hV6ObNARs | 766 | 739 | 23 | 4 |

94 % (1,302 of 1,385) are in step; before, as many were three frames out. Most of the rest come in two stretches of the show (our frames 2061 to
2089 and 2940 to 3004), a frame out; why was not looked into.

- **The textures say the list isn't drawn at once.** As fighters are chosen the game sends a face's textures so late that, drawn at once, Akira had another
  fighter's brows and beard for two frames; drawn two frames later he has his own. It is rare: 3 lists of 10,500 differ by more than 1,000 pixels.
- The frame at a cut whose backdrop is neither the old nor the new one, seen on the first capture, isn't made here: the board copies the
  map while it is being shown, and here the maps are taken at one moment. MARE shows the old backdrop there or the new one.
- **Taken as likely, not measured**: that the polygons are drawn in the frame before they are shown (the textures and colours are taken
  then), and that the first line comes 40 lines after the interrupt.
- The time it takes: about 0.4 ms a frame more on an M4.

## Custom soundtrack

A player's own music in place of the board's, with the NAOMI games' player (`naomi/port/soundtrack.h`). The sound board's program is
watched, never changed (`boards/model2/sound_driver.h`). The game speaks MIDI to it down the serial line: AD 10 nn (controller 10 on
channel 13) starts piece nn of the 31 in the program's table at 0x8F24, its effects are note-ons on channel 14 and the announcer AD 22 nn.
A voice is the music's when byte 6 of its entry in the program's voice table (0x2800, 16 bytes a voice) is 0 as it is keyed on: the
program's own sequencer plays it; the game's notes have 1 or 2 there. While a file plays, those voices are left out of what is heard and
play on, into the board's DSP too, and what is heard of the effects comes from ST-V's second, heard DSP (`stv/sound_chip.h`). Measured
over 6,000 frames of attract and a fight: the state is the same with the soundtrack on and off; a run hearing only the music's voices and
one hearing only the rest add up to the plain sound, all but a DC of 8 (under -50 dB), from half a second after the file starts (the
board's echo of the music dies away in that time); `--rollback-test` gives the plain run's sound bit for bit, run-ahead 1 too but for the
first 0.8 s of a run's first file (the heard DSP copied from the board a frame apart).

## Virtua Fighter 2's training

`games/vf2/src/features.cpp` tells the shared training mode (`runtime/fight/training.h`) where the game keeps things. All of it was found
on 2026-12-27 by playing the same moves from one state and comparing the memory; most of that with Akira against Akira.

- **When a fighter is free** was measured, not read off the picture: a punch pressed at each frame after a hit, a guarded hit and a missed
  move began a new move on the first frame the state byte says so, and never before (but for the game's own punch combos). Akira's punch
  comes to 9 frames of startup, 2 active and 11 of recovery; +3 when its first active frame hits a fighter standing still, +2 when that is
  guarded, and +3 guarded when it is the second that lands. A second punch, on a fighter barely out of the first, gave +7. No table for this game was found to hold that against. Virtua Fighter 3tb's lists the punch
  at 9 frames and +2 guarded, but that is another game.
- **Hit boxes** are the game's own 30 balls to a body, drawn through the matrix it gives the TGP. The camera's lens (600) and the middle
  of the picture were fitted to a picture, to about 2 of its dots. Which limb strikes is a code of the attack's. Ten characters pressing at
  random landed 355 hits: for 346 of them the code is one we name, and the limb named touched the other's body in 90 of 100 and was within
  5 cm in 99. The other 9 (codes 34 and 39) show no red. That the game's own test uses these balls, and just these of the limb, is
  likely from that and not proven. Balls are drawn on a fighter even while nothing can hit them.
- **Start over** puts the fighters 2, 1 or 4 m apart, either way round, and turns them to face each other.
- **The dummy** guards with the button, and holds down with it against what the game marks as low.
- **Breaking throws**: from one moment of each throw found (all ten characters, 80 short stick commands with each pair of buttons), the one thrown
  pressed each pair of buttons on each frame. The throws of Punch and Guard alone are broken by Punch and Guard, pressed or held, with the stick
  anywhere, up to 8 frames after being caught. The 21 others that do harm were not broken by any buttons pressed again and again in any
  direction, at any time: the dummy can't break them either.
- **Getting up**: left alone, someone thrown can act 96 to 146 frames after landing. Guard pressed again and again makes it 67 with every
  character; with the stick to a side 63, moving away. Punch and Kick get up as soon but attack. The dummy presses Guard.
- **Full health** is the match's own number at 005000A0: 220 between two people, 176 against the computer. (Until 2026-12-27 a byte was read
  that only happened to be 220 as a fight began, and the refill of health could leave a player with less than before.)
- The check was seen to fail with a replay one frame late, with the kick left out, and with fighters moved across but not turned round.

## Checked, and not

- Every stage, the ending, name entry and game over with all ten characters, and every item of the test menu, were looked at in small pictures;
  each stage closely beside a real board's (above). The memory test finds every ROM good, and the TGP test everything.
- **Dural in a player's hands** (2026-12-27). The board has it: with VERSION at 2.1 in the test menu's Game assignment, hold Start as you choose,
  and one time in 16 the fighter is Dural (0000C8AC for player 1, 0000C9F0 for player 2; a player's tip on GameSpot says the same). The one in 16
  is a byte in the battery RAM, 01D03001, whose two halves must be alike. The option "Play as Dural" (off as shipped) makes both true while Start is
  held on that screen, and leaves the settings as they are. Tried: either player, both, alone, someone joining, Start let go too soon
  (the ordinary fighter), the time running out (the same); a rollback on every frame; online with the option on for both, and for one only.
  Three seeds of 9,000 frames, the first match Dural against Dural: 258 of 1.5 billion i960 instructions interpreted, none of the TGP's.
- A state saved and read back every 37 frames gives the same 2,700 frames as an unbroken run.
- **The speed** is held against captures of two boards, with one figure fitted (above). Polygons take no time here.
- Subtraction with carry (`subc`) follows MAME, whose reading of the carry the core's audit disputes.
- Nothing has been held against the MiSTer core. What it could show is the logic, not the speed.
- **The window** (`boards/model2/cabinet.h`) is the shared front end: controls, sound, free play (a start takes two coins, counted at
  0059C380), save states and online play. Metal and the software picture gave the same states and sound over 2,400 frames. Nobody has
  played it by hand yet.
- **Input**: three frames from the stick and Guard to the picture, four from Punch and Kick, as the board by captures of two; one and two with
  Draw at once ([Input lag](#input-lag)).
- **Rollback and online**: 2,700 frames each run first with other controls and put back give the same states; two copies over a made-up
  bad line (40 ms each way) agree for a minute. The same on each of the eleven stages two people fight on, 600 frames and 24 seconds, by
  `boards/model2/checks/stages.sh build/model2 vf2 ../model2-roms two1 500064 500030 9 500056 510B2C:2:220 512B2C:2:220` (six minutes).
- **Older builds**: one from before 2026-12-28 loads a newer build's states, save slots and replays (it doesn't look at the two lists at their end)
  and goes on with the same game: tried with three states over 200 frames, a slot saved and loaded through the menu, and a replay. The newer build
  loads the older one's states too.
- **A whole match online** (2026-12-28): two copies on one Mac over a made-up bad line (40 ms each way, 1 in 100 lost), one with Draw at once and one
  without: both joined, chose, fought three rounds to 2-1, were given the win (0-1 on both sides) and began the next match. The same game at each of
  138 seconds, 463 rollbacks. Two machines, and a real line, have not been tried.
- **What is kept**: the game uses the battery RAM and never wrote the EEPROM. Both are saved, and are there after a restart.
- **Training** (below) passes `make check-dummy GAME=vf2`, and was looked at in pictures, not played by hand.
- **Internal resolution** (2x, 3x, 4x; 2026-12-27) draws the same list of polygons a second time with more pixels, beside the board's own
  picture, which stays the same to the bit: the picture and state of 8,000 frames were compared with it on and off. The maps (writing, bars,
  portraits) are the board's pixels, larger. At 3x the middle pixel of each three by three is the board's own in 93 to 95 of 100, and in all but
  0.04 of 100 within 48 of 255: finer textures are picked where there are pixels for them.
- **Drawing the larger picture** (2026-12-29). The graphics card gets each row's spans in front-to-back order, in groups of 64 pixels,
  with the texture sheets, the two layers of maps and the board's own colour tables (including the brighter B curve). It steps along each
  span in single precision just as the software does. The native picture and saved state stay on the board. When compute is unavailable,
  or with `MARE_SHARP_CPU=1`, the software draws the enlarged polygons on up to four threads.
  To check a build with translated code, build the `vf2-compare-sharp` target and run it in a scratch folder with
  `--game /path/to/games/vf2/game.cfg --roms /path/to/model2-roms --sharp 4:2 --frames 2400`. For a one-player run use
  `--play 4:900 --compare-from 900 --frames 3300` in place of the frame count. Repeat with scales 1 through 4.
  The check compares two machines' states, sound and pictures after each frame, and downloads the enlarged picture only in the test.
  It prints each differing frame and saves the two pictures with the largest difference.
- **Linux gives the same frames** (2026-12-27, x86-64): each line of the hash log over 4,000 and 9,000 frames of play is the Mac's. The i960's
  logarithms, powers and angles are our own since then (`cpus/i960/sums.h`), so that no system's library has a say; they changed none of 18,000
  frames. Windows has not been built or run yet.
- **Nothing is interpreted** over 9,000 frames of play (seed 7): none of 533 million i960 instructions, 561 million of the TGP's and 1,758
  million clocks of the sound 68000. The one instruction the 68000 finishes before it takes an interrupt was, until 2026-12-27 (0.2 %).

## Picking it up again

Virtua Fighter 2 joined MARE on 2026-12-27. No second game of the board has been started.

- **To build and check**: the set (`vf2.zip`) in `../model2-roms`; `make explore GAME=vf2` once (it makes `work/vf2`, which is never
  committed; it takes long), then `make check-game GAME=vf2 BUILD=build/model2 JOBS=3` and the stages' check above.
- **To look at anything**: `build/model2/checks/vf2-headless` runs without a window. `--shot` and `--shots` take pictures, `--watch` prints a number when it
  changes, `--hold` presses, `--at-most` and `--at-least` keep a number in bounds, `--save-state` keeps a moment. The head of
  `frontend/headless_model2.cpp` has them all, and `games/vf2/plays.txt` is full of examples.
- **Where the game keeps things**: 00500064 the stage, 0050002A the screen (3 the show, 7 the choice, 9 a fight), 00500030 the round's part (9
  fighting), 0050004F and 00500051 rounds won, 00500056 two people, 00500028 the clock (64 a second), 0059C380 coins, 00510000 and 00512000 the
  fighters. The rest is named in `games/vf2/src/features.cpp`.
- **Next**: somebody plays it and listens; the brightness, from a board's own output with its DISPLAY TYPE known; the sound's top end.
- **Merged with the rest** (2026-12-27): ST-V's Final Fight Revenge and the ZN's Sonic Wings Limited give the same 3,000 frames of state as before the
  merge. The sound chip and the EEPROM are shared with ST-V; the change of tempo leaves theirs as it was. The training check of the other fighters,
  whose line in the `Makefile` changed, passed for 20 of 22 then; tekken3 and tektagt were not reached.
