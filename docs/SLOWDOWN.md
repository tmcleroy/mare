# Slowdown: Off

A row on the Game page, for players who want full speed on a slow machine more than the board's own timing:

- **As the board**: the default, in Pure and in Enhanced.
- **Off**: busy scenes keep full speed, and the game needs less of the computer.

It is `slowdown_off` in the settings. An older setting called `slowdown` meant another thing and is not read. Online it is the host's for
both players, and a recording or replay plays with the value it was made with. One from before the option was there plays as the board.

## For a board

The front ends set `slowdownOff` before every frame, a frame run again included. A board fills in two things:

1. `kHasSlowdownOff = true` in its class (`boards/<board>/cabinet.h`, or `naomi/machine/naomi.h`): the row is offered.
2. What `slowdownOff` does. The board must not keep a copy of its own that a loaded state could leave wrong.

A game it does nothing for, or doesn't suit, has `slowdown_off = no` in its `game.cfg` and isn't offered it.

Off has two jobs, and both are measured before a board says it has it:

- **The game loses no steps in heavy scenes.** Its own steps are counted, with it on and off, in the same fight.
- **The computer does less work a frame.** Milliseconds a frame, the median and the 95th percentile, on the Steam Machine or the Deck.
  Giving the game more time alone makes this worse, not better.

And with it off: every game starts, loads and plays through a stage, and its music, its clock and its pauses keep their speed. With it
on, every frame's state is the same as before the option was there.

## Board by board

### ST-V

Off counts no waits for memory, the bus or the caches, runs the two main processors by turns, not clock by clock, and has the
sprites drawn in a quarter of their time (`Machine::SetFlat`). Each instruction's own clocks are still counted. Loading a save slot
keeps the player's own choice; a recording, a match and a frame run again have the one they were made with.

Final Fight Revenge loses 2 to 3 of its steps a second in busy fights as the board, and none or nearly none with Off. Its fight clock
counts steps, so **with Off its fights run faster by the clock on the wall**: in one, after the same time, the clock read 89 where the
board's read 94. That is the game at the speed it has when nothing holds it up.

The two processors take turns of 600 clocks (64 was tried first). In nine plays, of Final Fight Revenge, Shienryu, Radiant Silvergun and
Groove on Fight, both lengths gave the same steps, and 600 is less work. Cotton 2 loses 71 and 362 of its
steps in two plays of 83 seconds as the board, and 0 and 1 with Off.

| Game | Lost a second as the board | With Off |
|---|---|---|
| Final Fight Revenge | 2.1 to 2.9 steps | 0 to 0.2 |
| Groove on Fight | 2.7 steps in one play, 0.2 in another | 0.8 (the game's own slow motion), 0 |
| Cotton 2 | 0.9 and 4.4 steps | 0 and 0.01 |
| Shienryu | 0.1 to 0.2 steps | 0 to 0.07 |
| Radiant Silvergun | no steps; its sprites come late 0.7 to 2.0 times | 0 |

What it costs the computer, on the Steam Machine (2026-12-29, build 9eaaf5d9): milliseconds a frame in play, drawn by the graphics card at
1920x1080, with hit boxes, readouts and Rewind on. One save opened with each setting, the same controls, two
runs of 29 seconds each; both runs agreed within 0.1 ms in the median and 0.2 in the 95th percentile.

| Game | As the board: median, 95th percentile | Off | The game's thread on the processor, median |
|---|---|---|---|
| Final Fight Revenge | 7.5, 8.9 | 4.8, 6.5 | 7.3, with Off 3.4 |
| Shienryu | 5.5, 7.4 | 4.0, 5.5 | 5.1, with Off 2.9 |
| Cotton 2 | 5.4, 6.8 | 4.5, 6.0 | 4.7, with Off 3.4 |
| Groove on Fight | 4.8, 6.3 | 3.9, 5.2 | 4.7, with Off 3.4 |
| Radiant Silvergun | 6.1, 7.7 | 5.9, 7.6 | 5.6, with Off 3.4 |

Both settings keep 60 frames a second there. Not timed: a weaker machine (the Steam Deck).

Soukyugurentai, Cotton Boomerang and Guardian Force have had less: each stage begun and played with Off, no steps counted and nothing timed. Puyo Puyo Sun too:
played for 9,000 frames with Off, and its save states checked.

Checked in the other five (`off_check`: a play twice, run-ahead 1 and 2 with Rewind on and off, saves and recordings made with either setting
and by an older build; Rewind; online with either side hosting). The music keeps its pitch and tempo; a track can start a fraction of a
second sooner, when the game gets to it sooner. Compare it from one save opened with each setting and left alone: two plays with the
same presses turn into different fights, and their sounds then don't compare. Keep real gamepads out of such runs (`SDL_JOYSTICK_HIDAPI=0
SDL_JOYSTICK_MFI=0 SDL_JOYSTICK_IOKIT=0`): one that is connected plays along, and two plays then differ.

With less time counted a game reaches its own wait for the next frame sooner, and going round in that wait costs the computer what was
saved. So Off saves work only where such a wait is passed over (ST-V: `SH2::Again`).

### Model 2

Not offered. Virtua Fighter 2 loses no step in fights, and counting no time saves next to nothing (docs/MODEL2.md).

### ZN, Namco System 11 and 12, G-Net

Off runs the CPU at half as fast again (a ZN-1 at 50.8 MHz, a ZN-2 at 75 MHz), and a frame's drawing takes 4 ms at most: what the
graphics chip is given after that takes no time. The board's timers, the beam, the sound's samples, DMA and the movie decoder are all
worked out from the CPU's rate, so they keep the board's pace: only the program has more time. `Board::SetSlowdownOff` changes the
rate between frames only, and moves every time the board keeps to it (`Board::Retime`): the board's own (its events, the graphics chip
busy, the movie decoder, the EEPROM, DMA's hold on the bus) to the same moment at the new rate, rounded up; the CPU's (its pipeline,
the RAM's refresh), which count its own clocks, to as far from now as they were. What the waiting loops had learnt is forgotten. A
state made with Off says the rate it was made at (a mark of its own, and the rate); one made as the board is byte for byte as before.
Loading either is followed by the player's own choice at the next frame.

Offered only where it does its job. `slowdown_off = no` in the others' game.cfg, with the reason; `slowdown_off = less` where it takes
most of the slowdown away but not all, and the row says so.

How it was chosen. A hand that plays (`checks/playthrough.cpp`, seeds 1 and 2, 10,800 frames each, from the coin on) and the refreshes
with no new picture counted (`pictures:`; stops of more than 6 refreshes are loading and pauses and are left out). Out of 21,600, as the
board and with Off (the option itself, set as a player sets it: the same counts as the trial run that chose it), and the milliseconds
a frame on a quiet Mac mini, the median and one in a hundred (on a busy one both sides rose alike, the medians still within 0.5 ms):

| game | as the board | Off | ms as the board | ms with Off |
| --- | ---: | ---: | --- | --- |
| G-Darius (gdarius) | 2778 | 279 | 2.7 / 5.2 | 3.0 / 5.9 |
| Shikigami no Shiro (shikigam) | 2308 | 107 | 3.0 / 5.1 | 2.9 / 4.2 |
| Space Invaders Anniversary (sianniv) | 6084 | 394 | 1.4 / 2.5 | 1.6 / 3.0 |
| Psyvariar (psyvaria) | 372 | 0 | 2.8 / 4.0 | 2.5 / 4.1 |
| Psyvariar Revision (psyvarrv) | 299 | 8 | 2.9 / 4.4 | 2.7 / 4.2 |
| Brave Blade (brvblade) | 292 | 6 | 1.9 / 2.7 | 1.9 / 2.8 |
| RayCrisis (raycris) | 205 | 3 | 2.8 / 4.0 | 2.9 / 4.3 |
| Sonic Wings Limited (sncwgltd) | 187 | 0 | 1.4 / 1.9 | 1.4 / 1.8 |
| Night Raid (nightrai) | 159 | 2 | 2.6 / 4.0 | 2.6 / 3.7 |
| Plasma Sword (plsmaswd) | 97 | 16 | 2.5 / 5.2 | 1.5 / 3.3 |
| XII Stag (xiistag) | 885 | 6 | 2.5 / 3.9 | 2.5 / 4.1 |

Unlike ST-V's, **Off doesn't save work here**: the CPU's rate is higher, and a game with time left over goes round its wait for the next
frame longer. It costs next to nothing (the medians within 0.3 ms, G-Darius's 11 % the most), as it is for slow machines.

What else was tried, and why not: the CPU alone at x2 or x4 left most of the slowdown (the drawing holds them up too: x4 left 6053 in
Space Invaders Anniversary) and cost 30 to 150 % a frame; the drawing alone (x1 and 4 ms) left most in G-Darius and RayCrisis. x1.5 and
4 ms was the cheapest that did it. The three that keep some slowdown needed x3 (+30 to 70 % a frame) or a drawing budget below 2 ms
didn't help (sianniv).

Not offered:

- Little or none to take away (under 0.3 % of refreshes, or the same with any amount of time): Dead or Alive ++, Rival Schools, Fighting
  Layer, Bloody Roar 2, Ehrgeiz, Street Fighter EX2 Plus, Street Fighter EX Plus, Fighters' Impact, RayStorm, Tekken, Tekken 3, Tekken
  Tag Tournament, Tetris: The Grand Master; and Flame Gunner, Star Gladiator and Tech Romancer, which show a new picture every other refresh
  by design.
- Bloody Roar (447, at best 374) and Tekken 2 (576, at best 372): more time changes little, so what is left is the game's own way.
- Chaos Heat, Psychic Force and Strider 2: they show a new picture every other refresh as the board and every one with more time, so
  Off would make them run faster.
- Soulcalibur and Soul Edge: with a faster CPU they drop to every other refresh, a worse slowdown.

Proved:

- **As the board, frame for frame the same**: each frame's state hash (RAM, video memory, sound, pc, clock) with this board against the
  one before Off, from power-on through play: G-Darius, XII Stag, Space Invaders Anniversary, Sonic Wings Limited, and Tekken 2 (System
  11), 4,500 to 6,700 frames each.
- **The board's pace with Off**: from power-on with no hand, each picture of Off's found in the board's run (`vram` in the hash log),
  and Off's sound against the board's (loudness in 10 ms steps, 8 s windows, the offset that fits best). Off is ahead by how much the
  boot's and the busy scenes' waits were cut, and by nothing more: the offset stays the same for long stretches (Psyvariar 2,620 frames
  at +111, Night Raid 1,500 at +160, RayCrisis 2,100 at +341) and the music fits the board's at that offset (correlation 0.9 to 1.0
  in every game, 20 to 60 seconds at one offset). Where the sound can be found byte for byte (G-Darius at 70 s), it is the board's, 9.059
  s later. Space Invaders Anniversary, Shikigami no Shiro and XII Stag's pictures aren't found after the boot (with 4 ms their drawing
  is over within the frame, so the video memory at its end isn't the board's half-drawn one); their music fits.
- **States**: `SLOWDOWN_OFF=1 boards/zn/checks/state.sh` (saved and made anew every 37 frames, and through a slot's file in a fresh
  program) and `SLOWDOWN_OFF=50` (Off and back every 50 frames, the clock moved to 1.5 times and back), G-Darius and XII Stag: the
  same at every frame. A slot saved with Off and loaded as the board plays on.
- **Rollback**: `FEATURES=slowdown_off boards/zn/checks/rollback.sh`, G-Darius: the same at every state.
- **Rewind**: `FEATURES=slowdown_off boards/zn/checks/rewind.sh`, XII Stag and Psyvariar: every frame gone back to shows the picture
  shown there. (G-Darius's scene there doesn't move, as the board too, so the check can't tell.)
- **Recordings**: `FEATURES=slowdown_off=1 boards/zn/checks/replays.py`, G-Darius: two recordings with Off, 4,236 and 6,237 frames,
  the same at every frame when played back and in the viewer; a recording keeps the choice with its other features.
- **Online**: the row is on the Game page, so the joining side has the host's choice (`frontend/netplay.cpp`); the front end sets it
  before every frame, a frame run again included. Not tried in a real match.

### NAOMI, NAOMI 2 and Atomiswave

Off gives every scene the graphics chip draws 4 ms, whatever is in it (docs/TIMING.md in `naomi/`: the drawing time is what makes
these games miss frames). The CPU's time stays the board's. Here the row is offered only where `game.cfg` says `slowdown_off = yes`
(or `less`, where some slowdown stays, and the row says so): a game is measured first. A recording plays with the setting it was made with; one from before the option plays as the board. A save
state doesn't carry it: loading a slot keeps the player's choice, and a scene being drawn as it was saved ends when it would have.

Measured on an i7-7700K, 2026-12-28: made-up play, two runs, refreshes without a new picture in 10,800 (stops over 6 frames left
out), and the processor time of a run.

| Game | Missed, as the board | Missed, Off | Processor time |
| --- | --- | --- | --- |
| Virtua Tennis 2 | 307, 240 | 64, 18 | 15% less |
| Ikaruga | 96, 139 | 4, 5 | 19% less |
| Marvel vs. Capcom 2 | 71, 61 | 43, 0 | 12% less |
| Capcom vs. SNK 2 | 0, 32 | 0, 0 | 20% less |
| Dead or Alive 2 Millennium | 15, 20 | 0, 0 | 20% less |

The other games on 2026-12-29, the same way, three runs each (the first of 7,800 frames, the others of 10,800). The made-up play goes
another way once a frame isn't missed, so the shooters' runs with Off aren't the same scenes:

| Game | Missed, as the board | Missed, Off | Processor time |
| --- | --- | --- | --- |
| Senko no Ronde | 134, 160, 82 | 0, 0, 0 | 13% less |
| The Rumble Fish 2 | 125, 238, 151 | 19, 5, 10 | 22% less |
| Cannon Spike | 171, 128, 104 | 1, 1, 1 | 14% less |
| Border Down | 80, 110, 172 | 21, 41, 45 | 14% less |
| Capcom vs. SNK 2: Millionaire Fighting 2001 | 28, 4, 3 | 0, 0, 0 | 27% less |
| Trizeal (less) | 708, 1133, 1049 | 123, 239, 299 | 15% less |
| Under Defeat (less) | 1100, 1618, 1718 | 505, 959, 973 | 12% less |
| Fist of the North Star (less) | 111, 391, 343 | 1, 270, 2 | 15% less |

What Border Down still misses with Off is almost all five at a time, spread evenly. Not offered:

- Measured to help (the table), but not offered yet: Senko no Ronde. One online match of its play checks failed (2026-12-29), not explained yet.
- Little or nothing gained: Psyvariar 2 (476, 791, 855 missed; 385, 579, 667 with Off), KOF Neowave (72, 114, 84; 0, 84, 84), The
  Rumble Fish (279, 408, 619; 220, 371, 619), Melty Blood (19, 33, 30; 14, 28, 30), Power Stone 2 (6, 0, 6; none), Metal Slug 6 (a
  picture every second frame, either way).
- As many missed either way, mostly none: Initial D (in a race, the same pictures both ways, no frame missed), Ausf. Achse, Guilty Gear
  XX, Accent Core and Isuka, KOF XI, NeoGeo Battle Coliseum, Project Justice, Samurai Shodown VI, Street
  Fighter Zero 3 Upper, Dolphin Blue, The House of the Dead 2, The Typing of the Dead, Crazy Taxi and Zombie Revenge. One stage or course each, so a busier
  one could differ; of the last three little was real play. The processor time was less there too (26 to 33% in Initial D).

Tried and left out: 1 ms a scene (long stops in Marvel vs. Capcom 2 and Capcom vs. SNK 2), and a CPU that waits for nothing (14 to 43%
more processor time). Virtua Fighter 4 Final Tuned has the 4 ms always (`render_time = fixed`), so it isn't offered the row. Not
measured yet: a Steam Deck or Steam Machine.

At normal speed on the same PC, one scene a game (4,800 frames, two runs each way), Off took 14 to 27% off the processor time with the
Fast picture, and between 7% less and 4% more with Exact. It takes away the game's own slowdown; it doesn't by itself make a computer
that is too slow for a game keep 60 a second.

**The music.** Music plays at its own speed on the board, whatever the picture does, so a scene that slows down falls behind it. With
Off it doesn't: in one 250 s run of Ikaruga the stage's music stayed within 4 ms of the board's, and the boss, reached sooner, began its
own music 1.03 s earlier. By the end of that stage the action was so about a second from where the board has it against the music. (The
recorded sound was compared by a program, not by ear.)

**If what Off does is changed** (another time than 4 ms, or more than the drawing), a recording made with it plays differently: raise
the number `PlaysAs` in `naomi/port/replay_head.h` gives those games by one then.

**A possible later step: what Marvel vs. Capcom 2 still misses.** Off doesn't take all of its misses away. Four made-up matches, 10,800
frames each:

| Seed | As the board | Off (4 ms) | 2 ms |
| --- | --- | --- | --- |
| 11 | 71 | 43 | 43 |
| 12 | 61 | 0 | not run |
| 13 | 295 | 0 | 0 |
| 14 | 173 | 30 | 30 |

A shorter drawing time doesn't help, so seeds 11 and 14 were run again with Off and one of the CPU's waits taken out at a time:

| Taken out | Seed 11 | Seed 14 | The PC's processor time |
| --- | --- | --- | --- |
| nothing | 43 | 30 | |
| waits for DMA | 58 | 41 | about the same |
| waits for memory (cache misses) | 0 | 0 | 7 to 12% more |
| waits for the board's devices | 0 | 0 | 2 to 5% more |

What is left is the board's CPU time. Off could leave out the waits for devices too; it doesn't, as the CPU's time was to stay the
board's. Each change also makes the match play out differently, so two seeds are a strong hint, not a proof, and the step would need its
own checks (loading, states, online, recordings) in every game with the row.
