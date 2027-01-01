# Readable code: rewriting the game's routines

Translated code (`tools/translate.py`) is the game's SH-4 instructions one by one. Where a feature needs the game's
*rules* (when a round ends, how the clock runs, what the controls are, whether a hit is guarded), the routine is written
again by hand as ordinary C++ with names, in the game's sources (`games/<id>/src`), and runs in the original's place.
`runtime/rewrite.h` has the pieces; the model is cps2recomp's docs/READABLE.md.

```cpp
// 0x0C0387D8. Is a side knocked out (all three of its characters out of health)? ...
void KnockedOut(Guest &g) { ... }

{0x0C0387D8, "KnockedOut", KnockedOut, 0, 0x130, 0x1697A792u},   // (Game::rewrites)
```

**Since 2026-12-04 the rewrites only run with `NAOMICOMP_CPU_FIXED=1`:** they count cycles the way the CPU did before it
had the board's time (docs/TIMING.md). By default the game's own code runs in their place.

## The rule

A rewrite does exactly what the routine it replaces does: it leaves the same bytes in RAM (the stack's too, below the
stack pointer: what the game's code pushed and popped), the same registers, the same cycle count, and it hands back where
the game's code would (to PR, or on to another routine the game's code jumps to). Registers the original changes and no
caller reads can be named *free* (`rewrite::FreeR(n)`, `kFreeT`, `kFreeMac`, `kFreePr`) and then need not match; but the
frame hashes cover every register and all of RAM (an interrupt handler saves registers on the stack), so a rewrite with
free registers will not keep `--frame-hash` the same as the game's code, and the first rewrites name none.

**The cycles.** On the NAOMI the SH-4's cycle count drives the board: the frame, the timers, the DMAs' ends and the
sound all happen at cycle counts, between blocks of code. A rewrite that took no time would move every one of them. So a
rewrite says which of the game's blocks it passes through, in order: `g.Block(address)` at each (the blocks as
`runtime/blocks.h` cuts them: from where a branch lands to the next branch and its delay slot). The cost of each is read
from the code's bytes the way the translator and the interpreter count it, with what a conditional branch adds when taken
(bt and bf a cycle; bt/s and bf/s their delay slot) settled from where the rewrite goes next. A conditional branch not
taken goes on in a block of its own that starts at the next instruction (for bt/s and bf/s: at the delay slot).

**Stepping aside.** The CPU stops at the start of a block once the count reaches the board's next event (or an interrupt
is waiting) and lets the board catch up. Where the game's code would have stopped inside the routine, the rewrite cannot
(it is C++ in the middle of a call): `Block` sees it, the rewrite's writes are undone (every write the CPU makes in a
rewrite is noted with what it wrote over: `SH4::journal`), the registers put back, and the game's code runs that call
instead. A rewrite steps aside on a few calls in a hundred; calls that carry a frame's worth of work (the CvS2 routine
that runs a frame of the fight and the characters' code under it) would step aside on every call, so they are not
rewritten whole until a rewrite can wait for the board inside the game's routines it calls (the registers and stack at
each call are the game's, so the game's code could take over at the return: the next step). Writes outside RAM (the
sound chip, the video registers) cannot be undone: a rewrite that has made one goes on past a stop, late, and says so
(`late` in the counts; none in the rewrites so far). Keep such paths to the game's code (`when`, below).

With every feature off, a rewrite is the game. A feature is a few lines inside it, at the place in the rules it changes,
behind its switch.

## What a rewrite can use

- The CPU: `g.c` (`c.R[n]`, `c.T`, `c.PR`, `c.MACL` ...), and memory through it (`c.Read8/16/32`, `c.Write8/16/32`:
  the CPU's own reads and writes, so they are journaled and checked). `rewrite::Sext8` and `Sext16` for the SH-4's
  sign-extending loads. The game's header names the addresses (`mvsc2.h`, `cvs2.h`).
- `g.Block(address)`: the game's code would start that block here (above).
- `g.Push(value)`, `g.Pop()`: the game's `mov.l rN,@-r15` and `mov.l @r15+,rN`.
- `g.Call(address, returnTo)`: one of the game's routines not rewritten, called as `jsr`/`bsr` call it (PR set to the
  address after the delay slot, where the game's code goes on; the block there is counted). It runs on the CPU, a block
  at a time, translated code or a rewrite of its own; it must not wait (for the next frame, for an interrupt).
- `g.Return()` (to PR: `rts`) or `g.GoTo(address)` (a jump or `bra` to another routine): how the rewrite hands back.
- `when` in the rewrite's entry: asked before each call; when it says no, the game's code runs that call (MvC2's
  RoundStep stands in only in the fight: the other steps' routines write to the sound chip).
- The routine's bytes are checked (a length and a CRC-32: `tools/routine_crc.py` gives them from a RAM dump) before each
  call: both games load code over code, and where other code is there the game's code runs.
- A rewrite's address must be a block's start reached only by calls or jumps (a branch inside the routine to its first
  instruction would run the rewrite in the middle of the routine).

## Checking

`NAOMICOMP_REWRITE_CHECK=1` runs, at every call of a rewritten routine: the rewrite; then, with its writes undone and the
registers put back, the game's own code for it from the routine's start to where the rewrite handed back (a block at a
time, translated or interpreted as the run is); and compares every register (but the free ones), T, the other control
registers, the floating point registers, the cycle count, and every byte either of them wrote (the stack's included).
The game goes on from what its own code did. Differences are reported with the rewrite's name and the call's number:

    rewrite TimeUp (0C038814), call 3, differs: [0C2F8376] 01 (the game's: 00)

and at the end each rewrite's calls, how many stepped aside, how many were checked and how many differed. While
checking, a rewrite does not step aside at the board's stops: both it and the game's code run through them (late for
the board, so a checked run is not the same run as an unchecked one), and the check says if one would have stopped where
the other did not. While a rewrite's game code is being run for its check, the rewrites it calls are run, not checked
again; each is checked at its own calls from rewrites.

`NAOMICOMP_REWRITES=0` runs the game's code everywhere; `NAOMICOMP_SKIP_REWRITES=Name,Name` leaves some out;
`NAOMICOMP_REWRITE_STATS=1` prints the counts at the end.

`tools/check_rewrites.sh ROMS` is the gate: over the game's standard recipe and a random training session, the frame
hashes with the rewrites and without are the same, and the check finds no differences. `tools/check.sh` (translated
against interpreted) runs with the rewrites in both.

## How to find and write one

1. Find the routine: `NAOMICOMP_WATCH=lo-hi` names the block that writes an address you know (`pc` and `pr`);
   `tools/sh4dis.py RAM 0x0C000000 ADDRESS COUNT` disassembles a RAM dump (`--dump-ram FRAME:FILE`).
   For CvS2 and MvC2, name it first (below, "Names from the decompilations").
2. Read it to its `rts` (or the jump it leaves by). Name what it reads and writes in the game's header.
3. Write it with a `Block` at each block start its paths pass (where a branch lands, the instruction after a conditional
   branch, the address after a call), keeping the registers as the game's code leaves them (the last value each holds:
   the literals it loaded, the pointers it read again).
4. Add it to the game's rewrites with its length and CRC, build, and check it on a run that takes its paths (a training
   session; `--poke` to bring about the rarer ones: a knock-out, the clock at 0).

## Names from the decompilations

CvS2 and MvC2 have byte-matching decompilations of the very programs naomicomp runs (gibletto/cvs2-naomi-dc's US
build is the GDL-0008 disc, gibletto/mvc2-naomi-dc the `mvsc2` program ROM), so their routine names sit at our
addresses (0x0C0559C8 is `game_body`, 0x0C06DA10 `pl_guard_ck`). They are AGPL-3.0: the tools fetch them into
`work/symbols/` at a fixed commit and nothing of them is committed here. Read their C to understand a routine, then
write ours from the game's code as above; never paste theirs.

- `tools/symbols.sh [cvs2 mvsc2]` fetches each game's names and routine table (hash-checked).
- `tools/sym.py cvs2 0C0559D0` names the routine an address is in (`game_body+0x8 (s_play)`); `tools/sym.py cvs2
  guard` lists the names matching a pattern; `... 2>&1 | tools/sym.py cvs2 --annotate` names the addresses in a run's
  output (`NAOMICOMP_WATCH`, `NAOMICOMP_BREAK` reports). Data names have no sizes, so an address is named from one
  only within 0x100 bytes of it.
- `tools/sh4dis.py --symbols cvs2 RAM 0x0C000000 ADDRESS COUNT` labels routine starts and names call, branch and
  loaded-address targets.
- Their headers name the structures too (`include/pl_work.h`, `system.h`, `scr.h`, `vs_sys.h`: each field with its
  offset), so the games' facts headers (games/cvs2/src/cvs2.h, games/mvsc2/src/mvsc2.h) give each field its name in
  brackets beside what we found it to be. Where a name and our guess disagree, check it in RAM before trusting either:
  CvS2's +0x19A, taken from a dump for "the computer plays this side", is `blade_use`.

## The rewrites

| Game | Routine | Address | What | File |
| --- | --- | --- | --- | --- |
| MvC2 | RoundStep | 0C03856C | once a frame: the round's step (its routine from the table), then on to 0C039292; only in the fight | `games/mvsc2/src/round.cpp` |
| MvC2 | RoundFighting | 0C03876E | step 4, a frame of the fight: the step's countdown, then a knock-out or the clock run out end the round | `round.cpp` |
| MvC2 | KnockedOut | 0C0387D8 | a side's three characters all out of health: the round's result (a side, or a draw) | `round.cpp` |
| MvC2 | TimeUp | 0C038814 | the clock run out: the side with more health wins (equal: a draw), and the computer's character 25 rule | `round.cpp` |
| CvS2 | RoundStep | 0C0559C8 | the round's step's routine, from the table, by a jump | `games/cvs2/src/round.cpp` |
| CvS2 | RoundClock | 0C056BA0 | a frame of the round's clock (its frames, its seconds, time up) and the knock-out test | `round.cpp` |
| CvS2 | WantsToGuard, WantsToGuard2 | 0C06DA10, 0C06DAEC | does a character guard now: it can, it holds back (and the count of frames held back), and something of the other side's is near (a thing thrown with its box out, the other character in an attack guarded from afar). The game has the routine twice, byte for byte; one C++ serves both | `games/cvs2/src/guard.cpp` |

The guard test's reading half is also a plain function for the features (`SomethingToGuard`): CvS2's Dummy guards row
has the dummy hold back (standing or crouching) only while it says something is coming, or only from a combo's first
hit on.

## Next

- Let a rewrite wait for the board inside the game's routines it calls (above), so that the routines that carry a
  frame's work (CvS2's fight step 0x0C055F84, the characters' state machines 0x0C06745C) can be rewritten whole.
- Each game's input reading (the decoded bits MvC2 keeps at 0x0C2D6F24 on, CvS2's record +0x504) and MvC2's guard
  (the hit handling at 0x0C047DB2 and its guard test 0x0C048712; guarding high or low already reads the attack records
  they read), should the dummy's rows need the rules themselves.
