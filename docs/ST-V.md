# ST-V: where it stands, and what is next

Nine games: Shienryu, Groove on Fight, Final Fight Revenge, Radiant Silvergun, Cotton 2, Soukyugurentai, Cotton Boomerang, Puyo Puyo Sun, Guardian Force. Timing and the comparisons with the FPGA core are
in [ST-V-TIMING.md](ST-V-TIMING.md). (1 January 2027)

All nine run translated code on all three CPUs (a game is not done while an interpreter runs it).

| | Shienryu | Groove on Fight | Final Fight Revenge | Radiant Silvergun | Cotton 2 | Soukyugurentai | Cotton Boomerang | Puyo Puyo Sun | Guardian Force |
|---|---|---|---|---|---|---|---|---|---|
| **Runs translated** (`make check-native GAME=<id>`) | yes | yes | yes | yes | yes | yes | yes | yes | yes |
| Runs, full speed | yes | yes | yes | yes | headless 128 frames a second on the busy M4; not timed in a quiet window, nor on the Deck | headless 477 frames a second on the M4; not timed on the Deck | headless 287 to 293 frames a second on the M4 with other work running; not timed on the Deck | headless 400 frames a second on the M4; not timed on the Deck | headless 284 frames a second on the M4 with other work running; not timed on the Deck |
| Save states (`state.sh`) | same | same | same | same | same | same | same | same | same |
| Rollback (`rollback.sh`) | same | same | same | same | same | same | same | same | same |
| Online check (`online.sh`) | same | same | same | same | same | same | same | same | same |
| Practice tools, hit boxes | yes | yes | yes | yes, with a stage chosen | yes, with a stage chosen | yes, with a stage chosen | yes, with a stage chosen | practice tools, with a stage chosen | yes, with a stage chosen |
| Training mode (`make check-dummy GAME=<id>`) | - | passes, looked at in the real program | passes, looked at in the real program | - | - | - | - | - | - |
| Launcher: set found, Play, online, buttons, cover | yes | yes | yes | yes | set found, Play, online; the cover is where it looks for it | set found, program installed from a made-up release, Play; its covers are where it looks for them; not tried: its Online card | its covers are where it looks for them; its set is found and played by its program; not tried in the launcher: Play, its Online card | set found; its covers are where it looks for them; not tried: its Online card | its covers are where it looks for them; not tried in the launcher: Play, its Online card |

## Translated code

`make explore GAME=<id>` plays the game by itself, several times over, and notes what of its programs runs (`cpus/sh2/explore.h`,
`boards/stv/sound_explore.h`); `translators/sh2` and `translators/m68k` turn that into C++ in `work/<id>/native`, made from the game and
never committed. `cpus/sh2/native.h` says what it is written in terms of. A unit can be entered and left at
any instruction, and keeps the interpreter's time to the cycle. What the instructions do is written once, for both
(`cpus/sh2/execute.h`, `boards/stv/sound_m68k_ops.h`).

The two SH-2s go by one clock: what one does that the other could notice (a write, a read past its cache, a chip's register)
happens in the order it has on the board, to the cycle. In between, each runs on ahead with what stays inside it: its registers and what its cache
holds. Before it does, it keeps a copy of itself (`SH2::GoAhead`, `cpus/sh2/sh2.h`); if the other then does something that would have reached it
(an interrupt, a write to what it read ahead), it is put back to the copy and runs again to where it would have been. While
either sleeps or has a timer's interrupt on they simply take turns. The interpreter does the same, so `check-native` would not show a
fault in this order: a change to it is compared with a build from before the change, by `--hash-log`.

`make check-native GAME=<id>` compares a run translated with one interpreted: RAM, picture, sound, program counters and clock at every
frame, and the share of instructions translated, by CPU. Attract mode, and a play the explorer
has not seen (27 December 2026; the same at every frame of both):

| Translated, attract mode / play | first SH-2 | second SH-2 | 68000 | frames, each |
|---|---|---|---|---|
| Radiant Silvergun | 99.9991 / 99.9986 % | 99.9995 / 99.9995 % | 100 / 100 % | 4440 |
| Shienryu | 99.9987 / 99.9955 % | 99.9997 / 99.9978 % | 100 / 100 % | 3500 |
| Groove on Fight | 99.9862 / 99.9796 % | 100 / 99.9998 % | 100 / 100 % | 4440 |
| Final Fight Revenge | 99.9959 / 99.9955 % | 99.9996 / 99.9996 % | 100 / 100 % | 4440 |
| Cotton 2 | 99.9985 / 99.9960 % | 100 / 99.9953 % | 100 / 100 % | 3500 |
| Soukyugurentai (1 January 2027) | 99.9996 / 99.9941 % | 100 / 100 % | 100 / 100 % | 3500 |
| Cotton Boomerang (1 January 2027) | 99.9964 / 99.9798 % | 100 / 100 % | 100 / 100 % | 3500 |
| Puyo Puyo Sun (1 January 2027) | 99.9971 / 99.9928 % | 100 / 100 % | 100 / 100 % | 3500 |
| Guardian Force (1 January 2027) | 99.9982 / 99.9978 % | 100 / 100 % | 100 / 100 % | 3500 |

Later stages, endings and characters nobody has picked yet are where code not found so far would be: it is interpreted, and right all the
same. More plays (`SEEDS`, `PLAY`) find more of it.

A route in `game.cfg` whose name begins with `whole` plays a game from start to finish on the translated program itself, once the rest is
translated, and notes only what it still had to interpret (`build/checks/<id>-misses --explore FILE` also lists the instructions that were,
most often first). Cotton 2 has four: all seven stages with one player and with two, and both endings. Over a whole game (95,000 frames, two plays by random hands)
99.9928 and 99.9835 % of the first SH-2's instructions are translated, 99.9968 and 99.9967 % of the second's, and all of the sound CPU's. Soukyugurentai has two, each all six stages (75,000 frames); before them 99.90 % of the
first SH-2's were; after them, in two more by hands not seen, 99.970 and 99.983 %, and all of the other two CPUs'. Cotton Boomerang has two
(95,000 frames each); after them, in two more by hands not seen, 99.9775 % (all seven stages and the ending) and 99.9832 %
(over in stage 3) of the first SH-2's, and all of the other two's.
Puyo Puyo Sun has two: its courses won one after another, and a long play. Over four plays by hands not seen (25,000 frames each, every course to its
ending) 99.990 to 99.994 % of the first SH-2's are translated, 99.9999 % of the second's, and all of the sound CPU's. Guardian Force has five: three
from the practice stage on (75,000 frames each), and its last two stages played to their ends. One routine alone, met by one of the long plays, had kept
that play at 99.75 % of the first SH-2's; after them, by hands not seen, 99.997 % over two whole plays and 99.998 % in stage 7 with its boss and the
ending, and all of the other two CPUs'. Two faults of the translator came to
light there, for games translated before 27 December 2026 too, until they are translated again: a word that is data and changes, guessed to
be the start of a routine, kept the whole routine from ever being the right one; and a word that two programs loaded at one place have in
common was missing from the second.

Two of the sound drivers write over their own code as they run (NOPs over a branch, a number inside an instruction): `cut` and `? ` lines in
`translators/m68k/translate.py`.

To find a unit that goes wrong: build with `-DSH2_PART=ON`; `TURNS=<first clock>:<last clock>:<file>` writes a line a turn of either CPU, to
be compared with the interpreter's (the clocks are in `--hash-log`), and NATIVE_FROM and NATIVE_TO leave only some of the units.

## Custom soundtrack

Sega's sound driver (`boards/stv/sound_driver.h`) is watched, never changed: the song the game starts on sound control 0 (its music; 1 to 7
are its effects), and which voices control 0 keyed on, from byte 6 of each voice's work at 0x8000. While a player's file plays, only those
voices are left out of what is heard: they play on, into the board's DSP as well, and the board's state is the same with a soundtrack on or
off (`--state-log`, each frame of a game from the title to stage 3). Radiant Silvergun sends much of its music through the DSP (47 % of the
level), so what is heard of the effects comes from a second DSP (`sound_chip.h` Heard): the same program, fed only by the voices heard, its
own ring buffer, kept a frame at a time outside the state for run-ahead and rollback and started again as a copy of the board's DSP at
any other jump and when a file starts (the music's echo already in it dies away; started empty, the DSP's program gave a thump, an offset
of 20,000 against the game's 3,000 that took half a second to go). Measured in stage 3: the music heard with the file on is -53 dB of the music, plain, with run-ahead 1 and with `--rollback-test`
(the last two give the plain run's sound bit for bit); fed everything, the second DSP gives the board's sound bit for bit from its start. It costs about as much as the board's DSP, 1 % of a frame. A game whose tunes all come
as one bank's song 0 (Radiant Silvergun, Cotton 2) names them by their data: `MARE_MUSIC_LOG=1` prints each one asked for, and the sound
test in the board's test menu (Each game test) plays them in order. A tune not in a game's list is music all the same: a playlist plays on for it, named files leave it to the board, and stderr says its data.

| Game | Driver | Music on control 0 only |
|---|---|---|
| Radiant Silvergun | 2.2.0 | yes: 9 tunes, sound test 001 to 009; offered |
| Shienryu | 2.x (Sakura) | yes: bank 0's 25 songs by number (bank 1 holds the effects); offered |
| Cotton 2 | 2.10 | yes, songs by their data: all 25 (found in the cart ROMs, 23 heard over its 7 stages); offered |
| Final Fight Revenge | 2.2.0 | no: its effects are on control 0 too |
| Soukyugurentai | 2.04 | no: its music is on control 7 and its effects on 0 to 6 (`music_control = 7` in its game.cfg), songs by their data: all 22 (found in the cart ROMs, 17 heard); offered |
| Cotton Boomerang | 2.10 | yes, songs by their data, as in Cotton 2: all 22 (found in the cart ROMs, all heard; 15 are Cotton 2's too); offered |
| Guardian Force | 2.12 | no: its music is on control 7 and its effects on 0 to 6 (`music_control = 7`), songs by their data: 22 of the 23 found in the cart ROMs, all 22 heard; offered |
| Puyo Puyo Sun | not looked at | not checked |
| Groove on Fight | 1.33 | not checked |

## Run-ahead and frames nobody sees

With run-ahead the frame shown is one or two ahead of the game's own. The frames in between, those run while the board starts, and those on
the way to a stage are run without making their picture (`Machine::unseen`), unless a check, a shot or side art wants it; nothing else of the
frame is left out. The picture is always made when it is interlaced, and so is one that begins after a frame's late end: it belongs to
the next frame, which may be shown (Final Fight Revenge has such ends).

The frame ahead is kept and used as the game's next frame while the controls stay the same, now with Rewind on too: Rewind's moment is
copied from the board as it was before the first frame ahead.

The search for the game's own lag (the input lag readout, and the most run-ahead may hide) starts from the board as it is, so with a
kept frame it starts a frame or two later than without. Single tries can then differ: Shienryu's first, taken as play begins, reads 7
without a kept frame and 6 with one frame kept. What it settles on doesn't. With Rewind on the tries are now those of Rewind off.

## Next

1. Radiant Silvergun against the core: stage 3A is in step through its boss (ST-V-TIMING.md); next the other stages, then the
   other ways through the game. (The title's black right half is the board's own: the core shows it too.)
2. Side art.

## Groove on Fight, for whoever works on it next

Where it keeps things is in `games/groovef/src/features.cpp`. What was learnt on the way:

- A match is one fight, two against two: the partner steps in when the leader is down. Everything is there four times over (leaders, then
  partners); the one that fights is the leader while it has health.
- Health is never written alone. The life bar has two lengths of its own (+26 and +27 of the record), and the second only ever gets shorter
  until it meets the first: health given back without them sent it below nothing, and the bar's drawing over the game's stack (a crash some
  seconds later, in a jump to a task that was none).
- The gauge is not filled to give a special: at 6000 the game makes the fighter burst into flames for a second, and the burst hits. The
  specials held and the number shown are set instead.
- The camera is moved with the fighters, or the game pushes both back onto the picture and they change sides.
- Every 245 frames the game stops for two: one loop (06074242) copies 24 KB of a background from the cartridge to work RAM, and the
  match waits. A move that is on then is two frames longer; the training check allows for it. The FPGA core stops as long (ST-V-TIMING.md).
- The byte that is 1 while the characters are chosen (060CA478) is used for something else in a fight, where it is 1 now and then. It
  only counts outside one: it once put a round mark in a replay each time.
- The training session does not hold the choice's clock (20 seconds for four characters): what is not chosen by then, the game chooses.
- Headless script to a fight: `--hold c:3000:3005:1 --hold c:3040:3045:2 --hold c:3100:3106:0x10 --hold c:3200:3206:0x20
  --hold a:3400:3405:1 --hold b:3500:3505:1 --hold a:3650:3655:1 --hold b:3650:3655:1`; they move from about frame 4640.

## Soukyugurentai, for whoever works on it next

Where it keeps things is in `games/sokyugrt/src/features.cpp`. What was learnt on the way:

- Its cartridge shows the 8-bit EPROM three times: on the odd bytes, and twice more byte after byte (`cart/plain` in `game.cfg`).
- The bullets' boxes are as large as they look: in two plays a ship was taken 66 and 67 frames (its explosion) after the first touch.
- The date before a stage is the board's clock with months added and nothing carried over: with the clock in December it says month 15.
- It writes some sound commands command first and some parameters first (those that waited in its own queue, copied from the last byte to the
  first). Read as they are written, a boss's song was missed and a fade looked like a song; so they are read when the driver takes them.
- With Slowdown off the game begins to make a stage ready in the frame it is set, so Start at stage has it begun again.

## Cotton Boomerang, for whoever works on it next

Where it keeps things is in `games/cottonbm/src/features.cpp`. What was learnt on the way:

- It is Cotton 2's program grown: the same collision library and scenes read by name, at other addresses. Lives are the three characters, and the
  stages are scenes 6 to 12.
- Everything is drawn a camera's offset away from where it is (0603E83C, 12 down in the stages). Without it every hit box was 12 pixels too
  high. A ship moved around a bullet was hit within 8 pixels of the bullet's own place, its radius and the ship's together.
- Two counters keep a player from harm. +E22 is for enemies and shots; the game can count it down more than once in a frame, so 2 held there
  let hits through and 8 does not. What crushes (stage 4's ice, stage 6's blades) asks only +E1E. A real loss is the player's state (+D50) at 15;
  +539 is which character flies, and moves on a change too.
- The ship's place is written anew each frame from variables of its own (+6C, +84 and +90 of a player): a place written to the player alone is lost.
- The signs of the shots' levels are loaded by the game when it raises a level itself, so Full power shows there only once a character is lost.

## Puyo Puyo Sun, for whoever works on it next

Where it keeps things is in `games/puyosun/src/features.cpp`. What was learnt on the way:

- A Japanese set, and the board's BIOS here is the Japanese one: it says so on its warning.
- Its 8-bit EPROM is half the size of Soukyugurentai's: shown twice on the odd bytes, then twice byte after byte (`cart/plain`).
- A stage past a course's last freezes the game, so Start at stage stops at the last: 3 in the easy course, 13 in the normal, 8 in the hard.
- The pairs are in three tables made anew for each match (three, four and five colours), and a side has the address of its own. Next pair gives the
  player a table the computer does not use; the pairs already shown when a match begins stay the game's.
- With No nuisance Puyo nothing waits over the field, so there is nothing to offset, and no Sun Puyo come for it.
- A course is won stage after stage by the pokes of its `explore_route` lines, to its ending in some 8,000 frames.

## Guardian Force, for whoever works on it next

Where it keeps things is in `games/grdforce/src/features.cpp`. What was learnt on the way:

- It is not one program with scenes, as the two Cottons are: the title, the practice stage, the seven stages, the ending and the ranking are programs of
  their own, loaded over each other by number (0601F001 now, 0601F002 next). Only 0601F000 on is kept between them, the players' records with it. So each
  stage needs its own route for the explorer, and an address of one program means nothing in another, but for the few they all share.
- It has the Cottons' collision library (`boards/stv/success_hits.h`), and a camera too (0605570C). The shapes of more than one point are polygons, whose
  sides the library keeps worked out: all 1,289 of them in the three games' cartridges fit that.
- Both turn buttons together fire the special weapon.
- A tank is still lost with Out of harm on when a wall pushes it off the screen: that does not ask the counter that the tool holds.
- Continue? is a song shorter than the 512 bytes a tune is told by, so its number depends on the song before it: it is in the list once for each.
- One of the 23 songs in the cartridge (9de53e8e) was not heard in any play.
- Translated files brought from another computer keep their dates: if the objects here are newer, ninja leaves them, and the program runs half interpreted
  though every check passes. Touch the files first, and read the share `check-native` prints.

## Newest controls: the games of Success

Cotton 2 and Cotton Boomerang put each reading of the controls through two places in work RAM before a step of the game works on it, and each
place is read before the newer value is written to it: every press waits two frames that nothing needs. With Newest controls on
(`newest_controls`, for a game whose game.cfg has `controls_kept`) both places are given what is held now as a frame begins
(`Cabinet::FreshControls`, boards/stv/cabinet.cpp). Start, coins and the rest go the game's own way.

`boards/stv/checks/newest.py` proves it from a moment of stage 1 with two players: a stick or shot press is on the picture after 4 or 5 frames where it
was 6 or 7, 40 presses out of 40, both games, both players. On the screens where the game doesn't step once a frame, as the choice of characters, the gain is smaller.
Rollback, online play (the host's setting is the match's) and replays were checked with it on.
