# The BIOS services the games call

What the NAOMI BIOS's resident code does for MvC2 and CvS2 after boot, as facts to write our own C++ from (no BIOS
code or data goes into the repo). Found by disassembling the resident BIOS (RAM 0x0C018000-0x0C019FFF) and by
probing calls in headless runs (every call into the table from game code logged with its registers, and the structs
dumped after each call where they changed). "Inferred" marks meanings read from the code's shape or the NAOMI test
menu's items, not seen working.

## The table and who calls what

The BIOS leaves a table of 26 words at 0x0C018000; the game keeps its uncached address (0xAC018000) at 0x0C345180
(MvC2) and calls `table[offset]` through small stubs (MvC2 0x0C1F7F00 for +0x24, which also passes two stack
arguments; 0x0C1F7F20 for +0x28, 0x0C1F7F30 for +0x2C, ...).

| Off | Address | Called by the games | What (one line) |
| --- | --- | --- | --- |
| +0x00 | 0x0C018374 | no | returns the float at 0x0C018200 (1.0) in fr0 |
| +0x04 | 0x0C01837A | no | copies 8 bytes from 0x0C018204 + 8*r4 to r5 |
| +0x08 | 0x0C018398 | no | returns the word at 0x0C01F120 |
| +0x0C | 0x0C01839E | no | stores r4 at 0x0C01F120 |
| **+0x10** | 0x0C018436 | once at start | checks a coin-settings block, puts the region's credit limit in it, resets it to defaults if any field is out of range |
| +0x14 | 0x0C018422 | no | returns 0x0C018304 + 4*r4 (r4 > 28: 0): a 4-byte entry of the BIOS's 28 coin/credit presets |
| **+0x18** | 0x0C01862C | once at start | sets up the credit state: credits restored from the game's credit record, everything else cleared |
| **+0x1C** | 0x0C0185DC | once at start | clamps four words to a limit (the record's credits to the credit limit) |
| **+0x20** | 0x0C01874E | at start, and when the game redraws its credit display | fills the 16-byte credit display block (credits, coins, coins per credit, can-start status per player) |
| **+0x24** | 0x0C018E4C | every frame, from the game's interrupt handler | the coin/credit update: coin and service switches in, credits out |
| **+0x28** | 0x0C0183A4 | once at start (MvC2 twice) | copies the 20-byte block at 0x0C01F100 to r4 |
| **+0x2C** | 0x0C0183BC | once at start (MvC2 twice) | copies the 68-byte coin settings at 0x0C01F000 to r4 |
| +0x30 | 0x0C0198C8 | no | reads the cart board's ID words through 0xA05F7050/7054 (checksummed, retried until good) |
| **+0x34** | 0x0C01840A | once at start | 0x0C019E54 = (r4 == 1) (the per-player service credit mode) |
| +0x38, +0x3C | 0 | | (empty) |
| +0x40..+0x4C | 0x0C0195E8, 0x0C019724, 0x0C0199CC, 0x0C019794 | no | (not documented here; +0x48 sets 0x0C01FF00 = 2 and jumps into BIOS start-up code) |
| +0x50 | 0x0C019A38 | **only by the BIOS's own boot program** (before 0x0C021000) | DIMM board present? r4 != 0 and 0xA05F7418 (SB_GDST) busy: 0; 0xA05F703C reads 0xFFFF: -1 (no DIMM); else 1 |
| +0x54..+0x64 | 0x0C019A5E, 0x0C019A84, 0x0C019AD8, 0x0C019AEE, 0x0C019B7C | inside +0x24 only | DIMM board interrupt hook (below) |

Bold: the eight entries both games call after boot. Nothing else in 0x0C000000-0x0C020FFF runs from the game except
the interrupt path (0x0C000600 → 0x0C001CBA → 0x0C001D50 / 0x0C001004 / 0x0C001DC8, and 0x0C000620) and these
entries' internal subroutines (0x0C0183E0, 0x0C018846, 0x0C01886E, 0x0C0189E6, 0x0C018BD8, 0x0C0192F0, and +0x50
called from 0x0C0192F0). Checked by logging every block the CPU entered in 0x0C000000-0x0C020FFF after the game's
first instruction (MvC2: one run to about 4,300 frames of attract, one of 2,700 frames with three coins and Start; CvS2: 3,200 frames
with two coins and Start).

0x0C020000-0x0C020FFF holds leftovers of the BIOS's boot program (the game loads from 0x0C021000); nothing there
runs after the handoff. The BIOS's own boot program calls the same library (+0x50, +0x10, +0x1C, +0x18, +0x34, +0x20
from 0x0C033F14..0x0C0347C6 with its settings at 0x0C299248) before it hands over: those calls are not the game's.

## The structs

Four blocks are passed around. Offsets are bytes; all fields are 32-bit words unless said.

### Coin settings (68 bytes; the BIOS's copy at 0x0C01F000, MvC2's at 0x0C3451A0)

| Off | Field | Valid | Default | MvC2 / CvS2 at handoff | Meaning |
| --- | --- | --- | --- | --- | --- |
| 0x00 | credit limit | 9..24 | 9 | 9 / 9 (24 after +0x10) | credits stop being added at this many |
| 0x04 | players - 1 | 0..3 | 1 | 1 / 1 | how many players' credits are kept |
| 0x08 | chute type | 0..1 | 0 | 0 / 0 | 0: common credits (one pool, player 0's), 1: individual (a pool per player) |
| 0x0C | free play | 0..1 | 0 | 0 / 0 | not read from the caller: +0x10 sets it to (coin setting == 26) |
| 0x10 | coin setting | 0..27 | 0 | 0 / 0 | the test menu's coin/credit setting number (inferred); 26 = free play |
| 0x14..0x30 | sequence cost [8] | 1..5 each | 1 | MvC2 all 1; CvS2 2,1,1,1,1,1,1,1 | credits needed for sequence n (start, continue, ...: the game's state[0x00+4p] picks n) |
| 0x34 | chute 1 coins | 1..9 | 1 | 1 / 1 | coins counted per coin in chute 1 (multiplier) |
| 0x38 | chute 2 coins | 1..9 | 1 | 1 / 1 | same for chute 2 |
| 0x3C | bonus adder | 0..9 | 0 | 0 / 0 | every N coins add one more (0: off) |
| 0x40 | coins per credit | 1..9 | 1 | 1 / 1 | coins for one credit |

The sequence costs match the 16-byte per-region group in the cart header (header offset 0x1E0 + 16*region, bytes
8..15; the header copy sits at 0x0C01F400): CvS2's USA group has 02 there. The other fields' source is the BIOS's
settings (its EEPROM / test menu; inferred). Field names after the NAOMI test menu's coin assignments (inferred from
the ranges and how each is used).

### The 20-byte block at 0x0C01F100 (copied by +0x28; MvC2 keeps it at 0x0C34518C)

| Off | MvC2 | CvS2 | Meaning |
| --- | --- | --- | --- |
| 0x00 | 1 | 1 | region: indexes the credit-limit table at 0x0C019E34 (+0x10); 1 = USA (this BIOS is the USA one; inferred: 0 Japan, 1 USA, 2 Export, 3 Korea, 4 Australia as in the header) |
| 0x04 | 1 | 1 | unknown |
| 0x08 | 0 | 0 | unknown |
| 0x0C | 1 | 1 | unknown |
| 0x10 | "BBG0" | "BDV0" | the game's ID, from cart header offset 0x134 |

### Credit state (0xDC bytes; MvC2 at 0x0C3451E4; the game owns it, the BIOS fills it)

| Off | Field | Written by | Meaning |
| --- | --- | --- | --- |
| 0x00 [4] | sequence | the game | which sequence cost (settings 0x14 + 4*n) applies to player p |
| 0x10 [4] | credits | +0x18 (from the record), coin/service code | credits per player (common: [0] only) |
| 0x20 [4] | coins | coin code | coins toward the next credit |
| 0x30 [4] | bonus coins | coin code | coins toward the next bonus coin (bonus adder) |
| 0x40 [4] | coins in | +0x24 | coins to add this call, per chute: cleared, then switch releases + the coin-count argument |
| 0x50 | service count | service code | service credits given (stops at 9; cleared when a coin is counted) |
| 0x54 [4] | service hold | +0x24 | frames service switch n has been held |
| 0x64 [4] | coin meter | coin code | coins counted per chute (one counter when common, or the chutes' multipliers are equal) |
| 0x74 [16] | events | coin/service code | a ring of events: 1 coin counted (no credit yet), 2 credit added |
| 0xB4 | event write index | coin/service code | (0..15) |
| 0xB8 | event read index | the game | the queue is full when write + 1 == read |
| 0xBC [4] | coin-count copy | +0x24 | the coin-count argument, cleared at the end of each call |
| 0xCC | switches | +0x24 | this call's switch word |
| 0xD0 | switches before | +0x24 | the previous call's |
| 0xD4 | pressed | +0x24 | switches & ~before |
| 0xD8 | released | +0x24 | before & ~switches |

### Credit record (0x40 bytes; MvC2 at 0x0C3452EC; its address kept at 0x0C01FF04 by +0x18)

| Off | Meaning |
| --- | --- |
| 0x00 [4] | credits per player (copied from the state whenever a call to +0x24 counted something) |
| 0x10 [4] | credits added per player, accumulated |
| 0x20 [4] | coins per chute, accumulated |
| 0x30 | coins, accumulated |
| 0x34 | credits from coins, accumulated |
| 0x38 | service credits, accumulated |
| 0x3C | all credits, accumulated |

The game keeps it across resets (inferred: it restores credits from it at start) and shows it as bookkeeping
(inferred).

### Credit display block (20 bytes; MvC2 at 0x0C3452C0)

| Off | Written by | Meaning |
| --- | --- | --- |
| 4p+0 | +0x20 | credits (byte); common: player 0 only |
| 4p+1 | +0x20 | coins toward the next credit (byte) |
| 4p+2 | +0x20 | coins per credit (low byte of settings 0x40) |
| 4p+3 | +0x20 | status: 0 no credits and no coins, 1 not enough for the player's sequence, 2 enough (always 2 on free play) |
| 0x10 | +0x18 | players - 1, \| 0x80 when individual |
| 0x11 | +0x18 | free play (byte) |
| 0x12, 0x13 | +0x18 | 2, 1 (constants) |

In common mode +0x20 writes bytes 0..2 once (the pool) and the status byte at 4p+3 for every player.

### BIOS globals

| Address | At handoff (both) | Meaning |
| --- | --- | --- |
| 0x0C019E34 [8] | 9, 24, 24, 9, 9, 9, 9, 9 | credit limit by region (0x0C01F100[0]) |
| 0x0C019E54 | 0 | per-player service credits: set by +0x18 from backup SRAM (both words at 0xA020000C and 0xA0200104 == 1 → 1, else 0) and by +0x34; the games then pass 0 to +0x34 |
| 0x0C019E58 [4] | 0 | per-player service credits given (stops at 9; individual mode with 0x0C019E54 only) |
| 0x0C01F000 | above | the coin settings |
| 0x0C01F100 | above | the 20-byte block |
| 0x0C01F120 | 0 | the word +0x08/+0x0C get and set |
| 0x0C01F400 | header | a copy of the cart header (title per region, ID at +0x134, coin defaults at +0x1E0) |
| 0x0C01FF00 | 1 | BIOS state (1 while the game runs; +0x48 sets 2); the DIMM watchdog runs only when 1 |
| 0x0C01FF04 | (boot program's) | the credit record's address (+0x18) |
| 0x0C01FF0C | 0 | DIMM flags: bit 2 enables the watchdog, bit 3 stops +0x24 installing the DIMM interrupt hook |
| 0x0C01FF14, 0x0C01FF18, 0x0C01FF1C | 0 | DIMM interrupt count (the DIMM handler increments it), its value last frame, frames it has not moved |
| 0x0C01FF20, 0x0C01FF24 | 0 | the vector the DIMM hook replaced; a value for 0xA05F74A0/74A4 |

## The entries

### +0x10 (0x0C018436): check the coin settings

r4 = settings. Returns r0 = a bitmask of bad fields (0 = all good).

1. settings[0x0C] (free play) = 1 if settings[0x10] == 26, else 0. Bit 0 of the result if settings[0x10] >= 28.
2. If 0x0C01F100[0] (region) < 8: settings[0x00] = 0x0C019E34[region] (USA: 24).
3. Checks, bit by bit: 1 credit limit not 9..24; 2 players-1 >= 4; 3 chute type >= 2; 4 free play >= 2; 5 chute 1
   coins not 1..9; 6 chute 2 coins not 1..9; 7 bonus adder > 9; 8 coins per credit not 1..9; 9..16 sequence cost
   0..7 not 1..5.
4. Any bit set: the whole block is set to the defaults (credit limit 9, not the region's).

Both games: once at start on their copy (r0 = 0; the credit limit becomes 24).

### +0x18 (0x0C01862C): start the credit state

r4 = settings, r5 = state, r6 = credit record, r7 = display block. Returns r0 = 1 (left from the last store).

- 0x0C01FF04 = r6.
- 0x0C019E54 = 1 if the words at 0xA020000C and 0xA0200104 (backup SRAM) are both 1, 0 if both 0 or otherwise.
- state: 0x50, 0xB4, 0xB8, 0xCC, 0xD0, 0xD4, 0xD8 = 0; for p 0..3: credits[p] = record[p], sequence[p], coins[p],
  bonus[p], coins-in[p], meter[p], service-hold[p], coin-count copy[p] = 0; 0x0C019E58[p] = 0.
- display 0x10..0x13 as in the table.

Both games: once at start, right after +0x1C; 0x0C019E54 came out 0 (and +0x34 then writes 0 again).

### +0x1C (0x0C0185DC): clamp four words

r4 = limit, r5 = four words. Each word above r4 (unsigned) becomes r4; returns r0 = how many changed. Both games
call it once with the credit limit (24) and the credit record (clamping its credits).

### +0x20 (0x0C01874E): fill the credit display

r4 = settings, r5 = state, r6 = display block. Writes the bytes as in the table; the status is 2 on free play, 0
when the player's credits and coins are both 0, 2 when credits >= settings sequence cost[state.sequence[p]], else 1.
Players 0..settings players-1. No useful return.

+0x24 calls it at the end of every call. The games also call it directly: once at start, then when the credit display changes screens (MvC2 from 0x0C02AE96/0x0C02AE9E in attract and
0x0C1F8BFC/0x0C1F8C76 after Start; CvS2 from 0x0C0352C0/0x0C0352C8 and 0x0C13791C/0x0C137996).

### +0x24 (0x0C018E4C): the coin/credit update

Arguments: r4 = settings, r5 = state, r6 = display block, r7 = the switch word, stack +0 = four coin counts (one
per chute: coins to add now), stack +4 = credit record. Returns r0 = 1 when something was counted (a coin or a
service credit), else 0.

Switch word: bits 0..3 coin switches 1..4 (a coin is counted on release), bits 4..7 service switches 1..4.

1. The DIMM hook (0x0C0192F0, below).
2. Keeps the four credits; state switch words: before = switches, switches = r7, pressed, released.
3. For each chute n 0..3: coins-in[n] = 0, coin-count copy[n] = stack0[n]; service hold: if hold[n] == 0, it
   becomes 1 on a press of bit 4+n; otherwise it counts up while bit 4+n is held and drops to 0 when released; when
   it reaches 7 it goes back to 0 and service bit n is set (one service credit per press, after 7 frames held).
4. Common (chute type 0): for each chute n 0..3, coins-in[n] = (released bit n ? 1 : 0) + stack0[n]; then the common
   coin code. Individual: the same for chutes 0..players-1, then the individual coin code.
5. If counted: record[0..3] = credits, record[0x10 + 4p] += credits[p] - credits before.
6. +0x20 (settings, state, r6).
7. coin-count copy[0..3] = 0.

**Common coin code (0x0C0189E6)** (settings, state, service bits, record): for chute n 0..3 with coins-in[n] > 0:
coins-in[n] -= 1 (one coin per chute per call; the rest wait for the next call), 0x0C019E58[n] = 0, count one coin
(below) for player 0 from chute n & 1, record[0x30] += 1, record[0x20 + 4n] += 1. Then if any service bit and the
service count < 9: service count += 1 if credits[0] < limit; if credits[0] < limit and not free play: credits[0] +=
1 (at the limit: coins[0] = 0), bonus[0] = 0, event 2. record 0x38 += service credits, 0x34 += credits from coins,
0x3C += both.

**Individual coin code (0x0C018BD8)**: chute p (0..players-1) with coins-in[p] > 0: one coin for player p from chute
0's multiplier. Service: with 0x0C019E54 set, service bit p gives player p a credit (0x0C019E58[p] counts them, to
9); without it, one service press gives every player below the limit a credit (state 0x50 counts, to 9). Same record
sums.

**Count one coin (0x0C01886E)** (settings, state, player p, chute c; common mode uses p = 0): service count = 0 (and
0x0C019E58[p] = 0 in individual mode with 0x0C019E54). If credits[p] < limit and not free play: coins[p] += chute c's
multiplier; with a bonus adder N: bonus[p] += the multiplier, and each time it reaches N, bonus[p] -= N and
coins[p] += 1; then while coins[p] >= coins per credit: credits[p] += 1 (at the limit: coins[p] = bonus[p] = 0, stop)
else coins[p] -= coins per credit. Event 2 if a credit was added, else event 1. Always: the coin meter (individual:
meter[0]; common: meter[0] if both chute multipliers are equal, else meter[c]) += 1. Returns the credits added.

**Event (0x0C018846)** (state, e): if (write + 1) & 15 != read: events[write] = e, write = (write + 1) & 15.

**The DIMM hook (0x0C0192F0)**: +0x50(1): if no DIMM board (0xA05F703C reads 0xFFFF, as on both carts here) or GD
DMA busy, nothing. With a DIMM: +0x54(+0x64's address) checks that IML2EXT (0xA05F6914) bit 3 is on and the vector at
VBR+0x234 is 0x0C019B7C; if not, and 0x0C01FF0C bit 3 is clear, +0x58 sets them with interrupts masked (saving the old
vector at 0x0C01FF20, writing 0x0C01FF24 or 0x1109 to 0xA05F74A0/74A4). Then the watchdog: when 0x0C01FF0C bit 2 is
set and 0x0C01FF00 == 1, if the DIMM interrupt count (0x0C01FF14) has not moved since the last call for 1800 calls
(30 s) the BIOS writes 0x7611 to SB_SFRES (0xA05F6890): a system reset. Inert on carts: a C++ version can skip it
until a DIMM game needs it.

Seen: called once a frame (over 3,400 calls the gap was one frame but for a dozen of two), from the game's interrupt
handler (SR = 0x700000xx: BL set, register bank 1). r7 was 0 in every call of both games: the coins arrived through
the coin-count argument, one call per coin (MvC2's coins on headless frames 2000 and 2001 were counted on
consecutive calls). Each counted coin returned 1 and left: credits[0] + 1, an event 2 in the ring, coin meter[0] + 1,
the display (MvC2 after three coins: 03 00 01 02 / 00 00 00 02; CvS2 after one: 01 00 01 01, after two: 02 00 01
02), record credits and record 0x10 + 1. The games lower the coin meter themselves afterwards (MvC2 showed 2 after
three coins, CvS2 1 after two; inferred: they drain it to pulse the coin counter) and had not moved the event read
index (0) by the end of the runs. The switch bits (coin and service switches) were not exercised: the board's own
service switch (`--switch ...:service`) did not reach r7. The DIMM hook: +0x50 returned -1 every call (CvS2 sometimes
took its "GD DMA busy" exit at 0x0C019A44 instead), so nothing else in it ran.

### +0x28 (0x0C0183A4), +0x2C (0x0C0183BC): copy the settings out

r4 = destination. +0x28 copies the 20 bytes at 0x0C01F100, +0x2C the 68 bytes at 0x0C01F000, byte by byte. No
return value (r0 untouched). MvC2 calls both twice at start (0x0C34518C and 0x0C3451A0), CvS2 the same (0x0C294544 and 0x0C294558).

### +0x34 (0x0C01840A): service credit mode

0x0C019E54 = 1 if r4 == 1, else 0. Both games call it once at start with r4 = 0, after +0x18.

## Input: where the switch word and coin counts come from

The BIOS services read no input hardware: the game builds the switch word and the coin counts from the JVS reply
in the maple buffers itself (MvC2: 0x0C1F9380 builds them on the stack and in 0x0C345434, through 0x0C200994 /
0x0C1F99A8 / 0x0C1F9AE0, then calls its wrapper 0x0C1F91A0, which calls +0x24 through the stub 0x0C1F7F00 with the
settings 0x0C3451A0, state 0x0C3451E4, display 0x0C3452C0 and record 0x0C3452EC).

The services touch no maple, JVS or MIE state: only the structs passed, their own globals and the registers named
above (backup SRAM in +0x18; SB_GDST, the DIMM and IML2EXT registers and SB_SFRES in the DIMM hook). A C++ +0x24
takes the game's two inputs as they are: the switch word and the four coin counts.

## CvS2

The same eight entries, called in the same order with the same arguments: one library, the same struct layout, the
blocks contiguous in both games.

| Block | MvC2 | CvS2 |
| --- | --- | --- |
| 0x0C01F100 copy | 0x0C34518C | 0x0C294544 |
| coin settings | 0x0C3451A0 | 0x0C294558 |
| credit state | 0x0C3451E4 | 0x0C29459C (credits[0] at 0x0C2945AC: the address the CvS2 credit poke uses) |
| display block | 0x0C3452C0 | 0x0C294678 |
| credit record | 0x0C3452EC | 0x0C2946A4 |
| +0x24 called from | 0x0C1F7F18 (stub) | 0x0C136C38 |

The differences are data only: CvS2's sequence cost 0 is 2 (one coin shows status 1, two show 2), and its game ID is
"BDV0".
