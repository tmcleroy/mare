<!-- SPDX-License-Identifier: GPL-3.0-only -->
# MARE on a Steam Deck

Measured on 2026-12-27 on a Steam Deck OLED (SteamOS 3.9.5, on its charger, 15 W, the 1280x800 panel at 90 Hz), in Game Mode, on
the Deck's own screen. A game runs at full speed when it shows 60 frames a second; "1 in 20" is the time the slowest twentieth of the
frames took (the 95th percentile), against 16.7 ms.

## What a player gets, nothing changed in the settings

**Every NAOMI, NAOMI 2 and Atomiswave game runs at full speed.** So do the five ST-V games and all
34 ZN, G-Net and Namco games.

| Game | Frames a second | 1 in 20 | Slowest | Watts | Before this work |
| --- | --- | --- | --- | --- | --- |
| Initial D Arcade Stage 3 (NAOMI 2), in a race | 59.7 | 18.7 ms | 33 ms | 12.2 | 56 |
| Virtua Fighter 4 (NAOMI 2) | 59.6 | 19.6 ms | 26 ms | 13.2 | 47 |
| Dead or Alive 2 Millennium | 59.7 to 59.95 | 17.2 to 18.3 ms | 34 ms | 8.7 | 42 |
| Zombie Revenge | 59.95 | 17.7 ms | 36 ms | 6.4 | 52 |
| Power Stone 2 | 59.95 | 18.1 ms | 29 ms | 7.2 | 48 |
| Cannon Spike | 59.8 to 59.9 | 18.4 ms | 27 ms | 7.2 | 51 |
| The House of the Dead 2 | 59.5 | 19.0 ms | 64 ms | 5.9 | 57 |
| Crazy Taxi | 59.9 | 18.6 ms | 26 ms | 5.8 | 57.5 |
| Project Justice | 59.95 | 17.5 ms | 35 ms | 5.2 | 59.9, 12.9 W |
| Capcom vs. SNK 2 | 59.95 | 18.3 ms | 30 ms | 4.6 | 59.9, 9.4 W |
| KOF Neowave | 59.9 | 20.3 ms | 30 ms | 4.9 | 59.95, 8.2 W |
| Samurai Shodown VI (Exact picture) | 59.8 to 59.9 | 19.7 ms | 33 ms | 10.4 | the same |
| The other 23 | 59.4 to 59.95 | 17.1 to 21.9 ms | 73 ms | 4.3 to 7.3 | not measured |
| Radiant Silvergun (ST-V) | 59.8 | 17.2 ms | 26 ms | | 41 |
| Final Fight Revenge (ST-V) | 59.7 | 18.2 ms | 27 ms | | 38 |
| Cotton 2 (ST-V) | 59.8 | 17.5 ms | 27 ms | | 44 |
| Groove on Fight (ST-V) | 59.8 | 18.0 ms | 26 ms | | 52 |
| Shienryu (ST-V) | 59.8 | 17.2 ms | 26 ms | | 59.4 |
| Virtua Fighter 2 (Model 2) | 57.5, its board's own rate | 17.6 ms | 18 ms | 6.8 | not measured |

Virtua Fighter 2's frame is 17.4 ms, and its work 11.6 ms of that (12.2 in the slowest twentieth): Akira against Lau on one stage, 75 s in two plays
and 30 s more started as Steam does (its row's two times), polygons drawn by the CPU at the board's own size. So larger sizes have about 5 ms to spare, no more.

The first eleven are 30 s of play each, from a kept state, twice, with made-up presses. The 23 are 16 s of play once each, from power-on:
enough to see that none falls behind, not to find its heaviest place. The panel shows 90 pictures a second, so a game of 60 is held for
one refresh and two in turn; that is not in these figures.

## The 34 ZN, G-Net and Namco games

**All at full speed**, 59.8 to 59.9 pictures a second: 16 s of early play each, once, with made-up presses, from power-on (2026-12-27, the evening's build).
A sample, not each game's heaviest place; some were at a round's end or in a replay for part of it. "Work" is the port's own time a
frame, typical and in the slowest twentieth, of the board's 16.7 ms, over the last stretch of the run: what is left is room to spare. With a star:
practice tools on (nothing hurts the player, and full power where the game has it).

| Game | 1 in 20 | Slowest | Work | Watts |
| --- | --- | --- | --- | --- |
| Ehrgeiz | 18.1 ms | 26.9 ms | 13.0 / 14.7 ms | 7.0 |
| Rival Schools | 18.2 ms | 26.9 ms | 10.8 / 13.4 ms | 6.6 |
| RayCrisis * | 17.0 ms | 25.2 ms | 10.4 / 12.1 ms | 6.5 |
| Chaos Heat * | 23.0 ms | 31.2 ms | 9.6 / 11.5 ms | 6.4 |
| Psyvariar: Revision * | 17.0 ms | 25.4 ms | 9.2 / 10.9 ms | 6.6 |
| Psyvariar: Medium Unit * | 17.1 ms | 25.6 ms | 9.0 / 10.5 ms | 6.5 |
| Shikigami no Shiro * | 16.9 ms | 25.4 ms | 9.7 / 10.3 ms | 6.6 |
| Plasma Sword | 17.0 ms | 25.4 ms | 8.4 / 10.3 ms | 6.8 |
| Bloody Roar 2 | 17.1 ms | 25.4 ms | 9.6 / 10.2 ms | 6.6 |
| Tekken 3 | 16.9 ms | 25.6 ms | 9.3 / 9.6 ms | 6.4 |
| Tekken Tag Tournament | 16.9 ms | 25.4 ms | 9.3 / 9.6 ms | 6.6 |
| Night Raid * | 17.0 ms | 25.6 ms | 8.5 / 9.6 ms | 6.2 |
| RayStorm * | 17.0 ms | 25.4 ms | 8.3 / 9.2 ms | 6.4 |
| G-Darius * | 17.0 ms | 25.3 ms | 8.8 / 9.2 ms | 6.4 |
| Tech Romancer | 23.5 ms | 30.9 ms | 8.0 / 9.2 ms | 6.2 |
| Fighters' Impact | 17.0 ms | 25.4 ms | 8.8 / 9.1 ms | 6.7 |
| Soulcalibur | 17.0 ms | 25.5 ms | 8.4 / 9.1 ms | 6.5 |
| Fighting Layer | 16.9 ms | 25.6 ms | 8.2 / 8.7 ms | 6.2 |
| XII Stag * | 16.9 ms | 25.8 ms | 7.8 / 8.7 ms | 6.6 |
| Street Fighter EX2 Plus | 17.0 ms | 25.3 ms | 7.8 / 8.5 ms | 6.4 |
| Dead or Alive ++ | 17.0 ms | 25.7 ms | 7.7 / 8.5 ms | 6.4 |
| Soul Edge | 18.7 ms | 26.6 ms | 7.1 / 8.1 ms | 6.3 |
| Tetris: The Grand Master | 16.9 ms | 25.6 ms | 7.1 / 7.2 ms | 6.5 |
| Star Gladiator | 19.9 ms | 28.0 ms | 6.7 / 7.1 ms | 6.3 |
| Tekken 2 | 17.0 ms | 25.8 ms | 6.7 / 7.0 ms | 6.4 |
| Street Fighter EX Plus | 16.9 ms | 25.6 ms | 6.7 / 6.9 ms | 6.3 |
| Brave Blade * | 16.9 ms | 25.5 ms | 6.2 / 6.8 ms | 6.1 |
| Psychic Force | 20.6 ms | 29.5 ms | 4.4 / 6.7 ms | 6.0 |
| Strider 2 * | 21.4 ms | 29.9 ms | 5.9 / 6.7 ms | 5.9 |
| Space Invaders Anniversary * | 18.3 ms | 26.9 ms | 5.1 / 6.7 ms | 5.8 |
| Bloody Roar | 17.0 ms | 25.4 ms | 6.2 / 6.6 ms | 6.7 |
| Tekken | 16.9 ms | 25.5 ms | 5.6 / 6.4 ms | 6.4 |
| Flame Gunner * | 19.9 ms | 29.4 ms | 4.9 / 5.2 ms | 5.6 |
| Sonic Wings Limited * | 16.9 ms | 25.5 ms | 4.8 / 5.0 ms | 6.1 |

Tech Romancer, Chaos Heat, Strider 2, Psychic Force, Star Gladiator and Flame Gunner seem uneven (1 in 20 at 20 to 24 ms) and are not: they draw
a new picture every second frame, a heavy frame and a light one by turns, and a picture is shown as soon as it is done. Two frames together
take 33.4 ms, within 1 ms for 97 to 98 % of them, so new pictures come evenly and only the repeats between them do not. (That the picture
changes every second frame was looked at in Psychic Force, Flame Gunner and Star Gladiator; the other three have the same beat.)

**The slowest frame of these tables is too high.** The runs were not started by Steam, and SDL's own driver for the Deck's controller then holds
up every 101st or 202nd frame for about 8 ms. Started by Steam the programs leave that driver out: Tekken 3 then went from 10 such frames in 16 s to none,
its slowest from 25.6 to 20.4 ms. The NAOMI games' program did not leave it out, so players had it there: Dead or Alive 2 Millennium 8 in 24 s,
1 with the driver off. Its fix (`naomi/port/main.cpp`) is in builds after the evening of 2026-12-27.

## Where the time went

- **The picture.** At the board's own size MARE draws a NAOMI picture on the processor, exactly as the board's chip does. That took more
  than the Deck's four cores have to give. The graphics card draws it now ("Accuracy at 1x": Automatic is Fast on a Steam Deck, and
  elsewhere Exact unless that is too slow, below; the player's own choice stays).
- **NAOMI 2** was drawn by the graphics card already. Its limit was one thread that made the board's lists into triangles. Three make them now.
- **ST-V**: one thread at 98 %, nearly all of it the two main processors, taken in turn after every instruction. Now they take turns only
  where it can matter, their timers count when somebody looks, the video chips draw on a thread of their own, and the Linux build compiles
  the games from counts of what runs in play (`tools/release/count_stv.sh`). Every frame's state, 24 pictures a play and the sound are the same as before,
  in two plays of 9,000 frames of each of the five games. Final Fight Revenge has the least to spare: 14.5 ms of work a frame, 17.0 in the slowest
  twentieth, of the board's 16.7; the other four take 6 to 8 ms.

The board's own speed and slowdown are the same with either picture: every frame's state was compared, below.

## Exact and Fast, side by side

The 33 games with one graphics chip, 14 to 24 frames each from menus and play, drawn both ways from the same presses. **The board's state
was the same on every frame in all 33.** Everywhere, Fast lacks the board's fine dots (its dithering). Differences beyond that:

| | Games |
| --- | --- |
| The same but for the dots | Cannon Spike, Capcom vs. SNK 2 (both), Guilty Gear XX, King of Fighters XI, Akatsuki Blitzkampf, Metal Slug 6, Marvel vs. Capcom 2, Psyvariar 2, The Typing of the Dead |
| Slightly different, found only side by side | the other 23: a seam or an edge a pixel over, a faint tint on white (Ikaruga), layers of a blade's flash in one frame (Senko no Ronde), the far road and grass a little sharper (Crazy Taxi) |
| A difference seen in play | none |

At the worst frame of each game, at most 0.8 % of the picture is off by more than 48 of 255. The largest: The House of the Dead 2
0.76 %, Trizeal 0.70 %, Crazy Taxi 0.60 %.

On a Mac (Metal), frames 1500 and 3000 against the processor's own picture (`--software`), off by more than 32 of 255: Virtua Fighter 4
0.31 % and 0.12 % (3.78 % and 8.73 % before: its trees and walls were blurred, as SDL's Metal side does not read the bias that chose the
textures' level; the shader chooses it now, at every size), Initial D none, Project Justice none, The House of the Dead 2 0.03 % and 0.02 %.

Two copies, one with each picture, played online against each other (50 ms late, 1 packet in 20 lost): the same on every frame, so players
need not agree on it.

What comparing found wrong in Fast, all put right: health bars missing (Akatsuki Blitzkampf), pieces of walls missing (The Typing of
the Dead, The House of the Dead 2), the ship showing through a flash (Psyvariar 2), panels a pixel off (Project Justice), sheets of
sprites decoded so slowly that the game ran at 23 (Samurai Shodown VI). The same code draws 2x to 4x on every
system, so those are better for it too.

State, rollback and online play were checked on Dead or Alive 2 Millennium, Cannon Spike and Virtua Fighter 4: the same.

On any other computer Automatic begins with Exact, measures, and changes to Fast if the computer does not keep the board's
speed with it (`naomi/port/auto_picture.h`: how it decides and what it
keeps; Exact is tried again after 30 days, and with another build, graphics card, processor or resolution). Measured on 2026-12-27 on a PC
with an i7-7700K and an R9 380X, in the games' demos at 1x: Crazy Taxi, Cannon Spike, Zombie Revenge, DOA2 Millennium and The
House of the Dead 2 each changed once and began the next run with Fast. The heaviest 300 frames before it and the slowest after it,
in frames a second: 55.9 and 55.1, 54.1 and 58.7, 56.1 and 58.8, 41.4 and 55.3, 50.1 and 58.4. What is still under 60 after it is single
long frames where a new scene's textures were made one by one; since they are sent together (below), much shorter ones. The median frame takes 5 to 13 ms. The King of Fighters XI, which holds 60 with Exact, stayed with it. A match of DOA2
Millennium between Exact and Fast: 4,598 frames, the same state on both sides.

A scene's new textures go to the graphics card in one buffer, where each had its own. The longest frame at a scene change on the same PC,
at 2x, the board's part of it with the textures, two runs each way, with nothing written to the log during a frame (a line cost 25 to
50 ms there, and made our first figures too high): Crazy Taxi 287-303 ms before and 47-48 after, DOA2 Millennium 123 and 27-28, Cannon
Spike 97-102 and 56-87, Zombie Revenge 72-80 and 43, The House of the Dead 2 102-132 and 55-77 (in its unseen boot checks). Pictures,
states and sound are the same. On a Steam Deck the same scenes, two runs each way: Crazy Taxi 89-91 ms before and 45-54 after, DOA2
Millennium 51-56 and under 40, Cannon Spike 65-67 and 49, and 59 and 48-50. A later frame of DOA2 Millennium stays at about 67 ms there.

Samurai Shodown VI keeps Exact on the Deck (`deck_picture = exact` in its game.cfg). It holds full speed with it, and one run in seven of
Fast fell to 39 frames a second; why isn't known.

## What to do next, the largest gain first

1. Final Fight Revenge: its two main processors write to memory all the time, and every write waits its turn.
2. The House of the Dead 2: one frame of 60 to 110 ms in each run.

None of it changes what the board does or when.
