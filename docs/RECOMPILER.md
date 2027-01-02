# The games' code, translated

A game here is its own program as native code: found by playing it, translated to C++ on the player's or builder's own
machine, and compiled into the game's program. Interpreters are for finding the code, for checking it, and for what is left over
(code no run has reached, the rare instruction below). **A game whose code is interpreted is not done.**

| Processor | Where | State |
|---|---|---|
| R3000A (every board) | `translators/r3000/`, `cpus/r3000/native.h` | translated; by game: `make check-native` |
| ARM7 (NAOMI's and Atomiswave's sound) | `naomi/tools/translate_arm.py`, `naomi/machine/arm7_ops.h` | translated in every game (`naomi/tools/check_sound.sh`), or the C++ driver: `naomi/docs/SOUND.md` |
| Z80 (QSound; Taito FX-1A) | `translators/z80/`, `cpus/z80/native_z80.h` | translated; by game: `make check-native` |
| Z80 with its program in banks (Kaneko) | `translators/z80/banked.py`, `cpus/z80/native_z80.h` | translated; `make check-native GAME=hvyunit` |
| 8751 (Kaneko's Mermaid) | `translators/mcs51/`, `translators/ops/`, `cpus/ops.h` | translated; `make check-native GAME=hvyunit` |
| 68000 (Eighting/Raizing) | `translators/ops/`, `cpus/ops.h` | translated; by game: `make check-native` |
| MN10200 (Taito's Zoom boards, G-Net) | `translators/ops/`, `cpus/ops.h` | translated; by game: `make check-native` |
| H8/3002 (System 12) | `translators/ops/`, `cpus/ops.h` | translated; by game: `make check-native` |
| C76 (System 11) | `translators/ops/`, `cpus/ops.h` | translated; by game: `make check-native` |
| TMS57002 (Taito's effects chip) | `translators/tms57002/`, `chips/tms57002_ops.h` | translated; by game: `make check-native` |

    make explore GAME=<id>        # plays it, finds its code, translates it: work/<id>/native, never in the repository
    make GAME=<id>                # builds it in; -DREQUIRE_NATIVE=ON stops a build that has a game without it
    make check-native GAME=<id>   # translated against interpreted, by hands exploring hasn't seen

## How it is found

`tools/explore.sh` plays the game with no window, by several hands at once that press at random (`--play SEED:FRAME`), and notes
which words of the program ran and where they were in memory (`cpus/r3000/explore.*`). The files are kept: another run adds to them.
A game loads parts of its program over others, so what was found is put together into images of the RAM, each agreeing with itself.
Games also write words of their own into routines, the BIOS's most of all (TGM, Flame Gunner). A unit must match the memory whole, so a routine is noted
as it stands with every word it has, and once a second of the game what has just run is looked at again if its routine has changed since.

What exploring notes is what ran, in parts; a unit is a whole routine, and it runs only if every word of it is there. So a routine could be put together
from parts that never stood together, and never run: in Street Fighter EX the BIOS's handler of interrupts, whose first words the game changes, and a routine two
programs share but for a word on a way not taken. No more playing finds that. The translated game knows it: `tools/playthrough.sh fit`
plays it, and each time a unit reaches the program counter but does not match, the routine is noted as the memory has it (`work/<id>/found-m<seed>.txt`,
`M ADDRESS:WORDS`), to be a unit just so. There that was 0.43 % of the clocks, of the 0.50 % that were not translated.
`translate.py` cuts such a note into routines again: where another program was loaded meanwhile, its routines end elsewhere, and there may be data behind them
that changes all the time (Flame Gunner: 88 states of three routines, whose code was the same in nearly all). What is noted in more than 32 forms
after that writes a word of itself over and over, or is data: `translate.py` names it and leaves it to the interpreter.

## What it becomes

`translators/r3000/translate.py` cuts each image into units, a routine each (700 instructions at most), and writes each distinct one once.

- **To the clock.** A unit does what `R3000::Step` does, the plain interpreter all is held to: the cache, the waits for loads, the
  queue of stores, the bus. What an instruction is and which registers it waits for is worked out when it is translated.
- **Entered anywhere.** The board may stop the processor at any clock, for an interrupt or a sound sample, so a unit can be entered at
  any instruction, in a jump's delay slot too. Runs of instructions that only touch registers are timed as one.
- **Checked against the memory.** A unit has its own words with it and runs only while the memory holds them; they are looked
  at again after anything that may have changed them (`R3000::CodeChanged`). So a program loaded over another is never mistaken.
  A store that changes a word of a unit in use counts too, for a program need not empty the cache: Shikigami no Shiro puts its own handler at
  the exception vector with plain stores.
- **Past the cache as well.** Code in ROM, and in RAM at `A0000000` up, comes over the bus an instruction at a time, and is timed so. Tekken's BIOS waits there.
- **Left** when control leaves it, when time is up, and at an instruction it can't do itself: `Step` does that one, and it goes on.

## The sound boards' Z80

Its program is in ROM and stays where it is, so it is simpler: `translators/z80/translate.py` makes one function of the whole program from
the addresses it was seen to run at and all that jumps and calls lead to. It is entered at any instruction, and left before the first one
whose time has not come and when an interrupt does (`Z80::budget`), so the sound chip's samples and the interrupts fall between the same
two instructions as when `Step` does it. `Z80::Run` counts the clocks spent in each.

## The other sound processors

`translators/ops/translate.py` needs to know nothing of a processor. Exploring notes each instruction that ran: where it is, its bytes, and what
came after it. Each becomes the processor's own `One` with those bytes as constants (`cpus/ops.h`): the compiler settles what the instruction is and what it
works on, and what is left is its work. What followed it becomes a jump. So a translated instruction cannot differ from the interpreted one, which is the
same text. Before every one the program looks whether it must stop (`Stops`: the time is up, a timer or an interrupt is due). A program's bytes are
compared with the ROM's, or the G-Net's flash, when the processor is reset; if they are not the same it is interpreted.

The effects chip gets its programs while the game runs, up to 256 words each. Exploring keeps every one there was; each becomes a function, and which
one is there goes by comparing its words after a load.

The Z80's translator is older (cps2recomp's) and writes the instructions out itself. `translators/z80/check.cpp` runs a translated program against the
interpreter from made-up states. Rival Schools showed what one-instruction tests had missed: `retn` lets interrupts in again, and one
that was waiting has to be taken there and then.

System 11's games also give the C76 code of their own, in the RAM it shares with the main processor (some 50 instructions, at B900 in Tekken).
That is not there when the processor starts and may change, so each of those instructions looks at its bytes before it runs, and is left to the
interpreter if they are others. What is in ROM is compared once, at the start.

## What shows it

`boards/zn/checks/native.sh` runs a game twice, translated and interpreted, by a hand (seed 99) that no exploring used, through the
start-up and 3,000 frames of play. RAM, picture memory, sound, program counter and clock must be the same at every frame, and 99 % of
the clocks must have been spent in translated code (`FLOOR`), the sound processor's and the effects chip's too. It prints each. `make check-game` runs it first.

A `DIFFERS`: build with `-DSTEP_LOG=ON` and halve the units with `NATIVE_FROM` and `NATIVE_TO` until one is left. A share that is
too low: explore with more seeds, or longer (`SEEDS="13 14 15" PLAY=12000`).

### The Sony ZN, Namco and G-Net games, one by one

"Not translated" is everything the interpreter did of the main processor's work: whole stretches of code nobody had found, and single steps, one
instruction at a time where translated code hands over (an interrupt taken, time running out behind a load on its way, a word read in two halves, code in a
ROM). For a 35-minute check, `tools/playthrough.sh check` uses seed 98, held out from discovery and fitting. It compares the translated and
interpreted runs frame by frame. Longer runs can uncover code missed in shorter ones. All 34 games have translated programs.

**35 minutes, December 28–30, 2026.** Where two hands played (seeds 98 and 97), the table gives the higher interpreter share.
Flame Gunner spent 0.002 % of main processor instructions in interpreted stretches and G-Darius 0.001 %.
Strider 2 had the highest overall share at 0.048 %, entirely single steps.

| Game | Frames, all the same | Not translated | Sound processor, not translated |
|---|---|---|---|
| Bloody Roar | 127,650 | 0.006 % | 0.000 % |
| Bloody Roar 2 | 127,650 | 0.001 % | 0.015 % |
| Brave Blade | 127,650 | 0.002 % | 0.000 % |
| Chaos Heat | 129,100 | 0.012 % | 0.001 % |
| Dead or Alive ++ | 127,650 | 0.004 % | none on the board |
| Ehrgeiz | 128,100 | 0.010 % | 0.001 % |
| Fighters' Impact | 127,650 | 0.006 % | 0.000 % |
| Fighting Layer | 128,600 | 0.001 % | 0.012 % |
| Flame Gunner | 127,650 | 0.003 % | none on the board |
| G-Darius | 127,650 | 0.003 % | 0.000 % |
| Night Raid | 129,100 | 0.004 % | 0.000 % |
| Plasma Sword | 127,650 | 0.004 % | 0.000 % * |
| Psychic Force | 129,300 | 0.008 % | 0.000 % * |
| Psyvariar: Medium Unit | 129,100 | 0.016 % | 0.006 % |
| Psyvariar: Revision | 129,100 | 0.014 % | 0.005 % |
| RayCrisis | 129,100 | 0.004 % | 0.000 % |
| RayStorm | 128,900 | 0.002 % | 0.015 % |
| Rival Schools | 127,650 | 0.002 % | 0.000 % |
| Shikigami no Shiro | 129,100 | 0.002 % | 0.000 % |
| Sonic Wings Limited | 126,900 | 0.001 % | none on the board |
| Soul Edge | 126,900 | 0.019 % | 0.000 % |
| Soulcalibur | 128,100 | 0.003 % | 0.000 % |
| Space Invaders Anniversary | 129,100 | 0.008 % | none on the board |
| Star Gladiator | 127,650 | 0.000 % | 0.000 % * |
| Street Fighter EX Plus | 127,650 | 0.007 % | 0.000 % * |
| Street Fighter EX2 Plus | 127,650 | 0.005 % | 0.000 % |
| Strider 2 | 127,650 | 0.048 % | 0.000 % |
| Tech Romancer | 127,650 | 0.017 % | 0.000 % * |
| Tekken | 126,900 | 0.001 % | 0.142 % |
| Tekken 2 | 126,900 | 0.001 % | 0.000 % |
| Tekken 3 | 130,500 | 0.028 % | 0.000 % |
| Tekken Tag Tournament (its hidden characters too) | 131,000 | 0.008 % | 0.001 % |
| Tetris: The Grand Master | 127,650 | 0.001 % | 0.000 % |
| XII Stag | 129,100 | 0.002 % | 0.001 % |

\* From 12 minutes with the Z80 translator as it is now; the 35 minutes were played before its last change (below) and read 0.072 %, Psychic
Force 0.44 %. Tekken's is the C76, whose code in shared RAM it may change (above).

A game with a higher interpreter share records it in `game.cfg` (`interpreted = `, in percent). The launcher marks those games
"Not native yet". None of the 34 has that flag.

**Code that is loaded over other code.** Street Fighter EX2 Plus loads each character's own code to one of two addresses, one for each player, so a play
finds only the characters it meets: hardly anything was left in the plays its lists were made from, 1.7 % in one they had not seen. Where
such parts stand in the ROMs as the memory gets them, `translators/r3000/modules.py` takes all of them from there; game.cfg says which (`code_parts = `).

That is so in Street Fighter EX2 Plus, Fighting Layer, Plasma Sword, Star Gladiator, Rival Schools and Tech Romancer. Where a part goes is not written
down for us: its own calls tell, for from the right address all of them land on a routine's first instruction. `tools/explore.sh` runs it for every
game that has a `code_parts`, so exploring again never loses them.

**Waiting.** A game with time to spare reads the same word round and round until an interrupt changes it. Such a loop is skipped to the next
thing that can happen (`R3000Bus::Steady`), with the clock and the registers as if every round had run: 7 to 11 % less work in Rival Schools and
Ehrgeiz. `-DR3000_NO_WAITING` builds without it, and the 35 minutes above were compared against that.

**A load thrown away.** A load's register gets its value one instruction late, and a second load to the same register in between throws the first
away. Translated code does that too now, where it used to hand over to the interpreter: most of the single steps of Night Raid and RayCrisis.

**The Z80 after `ei`.** Interrupts are let in only after the instruction behind `ei`, and that one used to be interpreted, every time: the 0.072 % of
all Capcom's games and the 0.45 % of Psychic Force. It runs translated now. Taking an interrupt is not counted: it is no instruction.
