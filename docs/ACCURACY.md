# How near each game is to its board

<!-- Made by tools/accuracy.py from boards/*/accuracy.toml, naomi/accuracy.toml and every game's accuracy.toml: change those, not this. -->

What was compared, with what, how it came out, and what is known to be missing. How the comparisons were made is in [ZN.md](ZN.md),
[ST-V-TIMING.md](ST-V-TIMING.md) and [the NAOMI's](../naomi/docs/ACCURACY.md). MAME is never the judge.

**Measured against** says what a game was held against, the nearest to its own board first:

| Measured against | Means |
|---|---|
| **Real board** (`board`) | A real arcade board running a game: a recording of it, or times taken on it |
| **FPGA core** (`fpga`) | An FPGA core of the board or its chips, simulated (or run in an FPGA) |
| **Console, same chips** (`console`) | A real console with the same chips (PlayStation, Saturn, Dreamcast): not the arcade board itself |
| **Chip's own program** (`chip`) | The program inside the chip, run as it is |
| **Documents** (`documents`) | The maker's manuals or published timing: worked from, not compared |
| **Emulator** (`emulator`) | An emulator (MAME, FBNeo, Flycast): never proof by itself, for it may be wrong the same way |
| **Other** (`other`) | Something else: `against` says what |
| **Nothing yet** (`none`) | Not compared with anything independent |

- **\*** : the game itself was not compared; the chips it shares with other games were.
- **(not all)**: a part of it has been held against nothing.

How it came out is the level:

| Word | Means |
|---|---|
| **same** | Held against something independent (a console, a chip's own program, an FPGA core) and the same, bit for bit |
| **measured** | Held against a real board or console, and the difference is known: the result says how much |
| **fitted** | A figure was chosen to agree with a real board, so agreeing there proves nothing by itself |
| **documented** | Made from the maker's published documents; not compared |
| **partly** | Something was compared, but too little to speak for the whole |
| **unproven** | Nothing independent has been held against it |
| **different** | Known not to be as the board is: the gap says how |

## At a glance

What each game was measured against; how it came out is under each game.

| Game | Board | Picture | Speed | Sound | Gaps written down |
|---|---|---|---|---|---|
| [Akatsuki Blitzkampf](#akatsuki-blitzkampf) | naomi | Console, same chips\* | Console, same chips\* | Console, same chips\* | 10 |
| [Bloody Roar](#bloody-roar) | zn1 | FPGA core | Console, same chips\* | FPGA core\* (not all) | 11 |
| [Bloody Roar 2](#bloody-roar-2) | zn1 | FPGA core | Console, same chips\* | FPGA core (not all) | 15 |
| [Border Down](#border-down) | naomi-gd | Console, same chips\* | Console, same chips\* | Console, same chips\* | 10 |
| [Brave Blade](#brave-blade) | zn1 | FPGA core | Console, same chips\* | FPGA core\* (not all) | 11 |
| [Cannon Spike](#cannon-spike) | naomi | Console, same chips\* | Console, same chips\* | Console, same chips\* | 10 |
| [Capcom vs. SNK 2](#capcom-vs-snk-2) | naomi-gd | Console, same chips\* | Console, same chips\* | Console, same chips\* | 10 |
| [Capcom vs. SNK 2 (Japan)](#capcom-vs-snk-2-japan) | naomi-gd | Console, same chips\* | Console, same chips\* | Console, same chips\* | 10 |
| [Chaos Heat](#chaos-heat) | zn2 | FPGA core | Console, same chips\* | Real board + FPGA core\* (not all) | 14 |
| [Cotton 2](#cotton-2) | stv | Nothing yet | FPGA core\* | Other (not all) | 10 |
| [Cotton Boomerang](#cotton-boomerang) | stv | Nothing yet | FPGA core\* | Nothing yet | 8 |
| [Crazy Taxi](#crazy-taxi) | naomi | Console, same chips\* | Console, same chips\* | Console, same chips\* | 10 |
| [Dead or Alive ++](#dead-or-alive-) | zn1 | FPGA core | Console, same chips\* | FPGA core | 9 |
| [Dead or Alive 2 Millennium](#dead-or-alive-2-millennium) | naomi | Console, same chips\* | Console, same chips\* | Console, same chips\* | 10 |
| [Dolphin Blue](#dolphin-blue) | atomiswave | Console, same chips\* | Console, same chips\* | Console, same chips\* | 10 |
| [Ehrgeiz](#ehrgeiz) | system12 | FPGA core | Real board | Documents\* | 10 |
| [Fighters' Impact](#fighters-impact) | zn1 | FPGA core | Console, same chips\* | Real board + FPGA core\* (not all) | 13 |
| [Fighting Layer](#fighting-layer) | system12 | FPGA core | Real board | Documents\* | 10 |
| [Final Fight Revenge](#final-fight-revenge) | stv | FPGA core | FPGA core | Nothing yet | 8 |
| [Fist of the North Star](#fist-of-the-north-star) | atomiswave | Console, same chips\* | Console, same chips\* | Console, same chips\* | 10 |
| [Flame Gunner](#flame-gunner) | zn1 | FPGA core | Console, same chips\* | FPGA core | 11 |
| [G-Darius](#g-darius) | zn1 | FPGA core | Real board | Real board + FPGA core\* (not all) | 18 |
| [Groove on Fight](#groove-on-fight) | stv | FPGA core | FPGA core | Nothing yet | 8 |
| [Guardian Force](#guardian-force) | stv | Nothing yet | FPGA core\* | Nothing yet | 8 |
| [Guilty Gear Isuka](#guilty-gear-isuka) | atomiswave | Console, same chips\* | Console, same chips\* | Console, same chips\* | 10 |
| [Guilty Gear XX](#guilty-gear-xx) | naomi-gd | Console, same chips\* | Console, same chips\* | Console, same chips\* | 10 |
| [Guilty Gear XX Accent Core](#guilty-gear-xx-accent-core) | naomi-gd | Console, same chips\* | Console, same chips\* | Console, same chips\* | 10 |
| [Heavy Unit](#heavy-unit) | kaneko-z80 | Real board | Real board | Real board\* | 17 |
| [Ikaruga](#ikaruga) | naomi-gd | Console, same chips\* | Console, same chips\* | Console, same chips\* | 10 |
| [Initial D](#initial-d) | naomi-gd | Nothing yet | Console, same chips\* | Console, same chips\* | 10 |
| [Lupin the Third: The Shooting](#lupin-the-third-the-shooting) | naomi-gd | Console, same chips\* | Console, same chips\* | Console, same chips\* | 10 |
| [Marvel vs. Capcom 2](#marvel-vs-capcom-2) | naomi | Console, same chips | Console, same chips | Console, same chips\* | 10 |
| [Melty Blood Actress Again](#melty-blood-actress-again) | naomi | Console, same chips\* | Console, same chips\* | Console, same chips\* | 10 |
| [Metal Slug 6](#metal-slug-6) | atomiswave | Console, same chips\* | Console, same chips\* | Console, same chips\* | 10 |
| [NeoGeo Battle Coliseum](#neogeo-battle-coliseum) | atomiswave | Console, same chips\* | Console, same chips\* | Console, same chips\* | 10 |
| [Night Raid](#night-raid) | zn2 | FPGA core | Console, same chips\* | Real board + FPGA core\* (not all) | 13 |
| [Plasma Sword](#plasma-sword) | zn2 | FPGA core | Console, same chips\* | FPGA core + Chip's own program + Documents (not all) | 12 |
| [Power Stone 2](#power-stone-2) | naomi | Console, same chips\* | Console, same chips\* | Console, same chips\* | 10 |
| [Project Justice](#project-justice) | naomi | Console, same chips\* | Console, same chips\* | Console, same chips\* | 10 |
| [Psychic Force](#psychic-force) | zn1 | FPGA core | Console, same chips\* | FPGA core\* (not all) | 12 |
| [Psyvariar 2](#psyvariar-2) | naomi-gd | Console, same chips\* | Console, same chips\* | Console, same chips\* | 10 |
| [Psyvariar: Medium Unit](#psyvariar-medium-unit) | zn2 | FPGA core | Console, same chips\* | Real board + FPGA core\* (not all) | 13 |
| [Psyvariar: Revision](#psyvariar-revision) | zn2 | FPGA core | Real board | Real board + FPGA core\* (not all) | 14 |
| [Puyo Puyo Sun](#puyo-puyo-sun) | stv | Nothing yet | FPGA core\* | Nothing yet | 8 |
| [Radiant Silvergun](#radiant-silvergun) | stv | FPGA core | FPGA core | Other (not all) | 11 |
| [RayCrisis](#raycrisis) | zn2 | FPGA core | Real board | Real board + FPGA core\* (not all) | 14 |
| [RayStorm](#raystorm) | zn1 | FPGA core | Real board | Real board + FPGA core (not all) | 16 |
| [Rival Schools](#rival-schools) | zn2 | FPGA core | Real board | FPGA core + Chip's own program + Documents (not all) | 14 |
| [Samurai Shodown VI](#samurai-shodown-vi) | atomiswave | Console, same chips\* | Console, same chips\* | Console, same chips\* | 10 |
| [Senko no Ronde](#senko-no-ronde) | naomi-gd | Console, same chips\* | Console, same chips\* | Console, same chips\* | 10 |
| [Shienryu](#shienryu) | stv | Nothing yet | FPGA core | Other (not all) | 10 |
| [Shikigami no Shiro](#shikigami-no-shiro) | zn2 | FPGA core | Real board | Real board + FPGA core\* (not all) | 13 |
| [Sonic Wings Limited](#sonic-wings-limited) | zn1 | FPGA core | Console, same chips\* | FPGA core | 9 |
| [Soukyugurentai](#soukyugurentai) | stv | Nothing yet | FPGA core\* | Nothing yet | 8 |
| [Soul Edge](#soul-edge) | system11 | FPGA core | Real board | Documents\* | 11 |
| [Soulcalibur](#soulcalibur) | system12 | FPGA core | Real board | Documents\* | 8 |
| [Space Invaders Anniversary](#space-invaders-anniversary) | zn2 | FPGA core | Console, same chips\* | Real board + FPGA core\* (not all) | 14 |
| [Star Gladiator](#star-gladiator) | zn1 | FPGA core | Console, same chips\* | FPGA core + Chip's own program + Documents\* (not all) | 14 |
| [Street Fighter EX Plus](#street-fighter-ex-plus) | zn1 | FPGA core | Real board | FPGA core + Chip's own program + Documents (not all) | 14 |
| [Street Fighter EX2 Plus](#street-fighter-ex2-plus) | zn2 | FPGA core | Real board | FPGA core + Chip's own program + Documents (not all) | 13 |
| [Street Fighter Zero 3 Upper](#street-fighter-zero-3-upper) | naomi-gd | Console, same chips\* | Console, same chips\* | Console, same chips\* | 10 |
| [Strider 2](#strider-2) | zn2 | FPGA core | Real board | FPGA core + Chip's own program + Documents (not all) | 17 |
| [Tech Romancer](#tech-romancer) | zn2 | FPGA core | Console, same chips\* | FPGA core + Chip's own program + Documents (not all) | 13 |
| [Tekken](#tekken) | system11 | FPGA core | Real board | Documents\* | 12 |
| [Tekken 2](#tekken-2) | system11 | FPGA core | Console, same chips\* | Documents\* | 11 |
| [Tekken 3](#tekken-3) | system12 | FPGA core | Real board | Documents\* | 8 |
| [Tekken Tag Tournament](#tekken-tag-tournament) | system12 | FPGA core | Real board | Documents\* | 11 |
| [Tetris: The Grand Master](#tetris-the-grand-master) | zn2 | FPGA core | Console, same chips\* | FPGA core + Chip's own program + Documents (not all) | 14 |
| [The House of the Dead 2](#the-house-of-the-dead-2) | naomi | Console, same chips\* | Console, same chips\* | Console, same chips\* | 10 |
| [The King of Fighters Neowave](#the-king-of-fighters-neowave) | atomiswave | Console, same chips\* | Console, same chips\* | Console, same chips\* | 10 |
| [The King of Fighters XI](#the-king-of-fighters-xi) | atomiswave | Console, same chips\* | Console, same chips\* | Console, same chips\* | 10 |
| [The Rumble Fish](#the-rumble-fish) | atomiswave | Console, same chips\* | Console, same chips\* | Console, same chips\* | 10 |
| [The Rumble Fish 2](#the-rumble-fish-2) | atomiswave | Console, same chips\* | Console, same chips\* | Console, same chips\* | 10 |
| [The Typing of the Dead](#the-typing-of-the-dead) | naomi | Console, same chips\* | Console, same chips\* | Console, same chips\* | 10 |
| [Trizeal](#trizeal) | naomi-gd | Console, same chips\* | Console, same chips\* | Console, same chips\* | 10 |
| [Under Defeat](#under-defeat) | naomi-gd | Console, same chips\* | Console, same chips\* | Console, same chips\* | 10 |
| [Virtua Fighter 2](#virtua-fighter-2) | model2 | Real board | Real board | Real board\* | 22 |
| [Virtua Fighter 4 Final Tuned](#virtua-fighter-4-final-tuned) | naomi-gd | Nothing yet | Console, same chips\* (not all) | Console, same chips\* | 10 |
| [Virtua Tennis 2](#virtua-tennis-2) | naomi-gd | Console, same chips\* | Console, same chips\* | Console, same chips\* | 10 |
| [XII Stag](#xii-stag) | zn2 | FPGA core | Console, same chips\* | Real board + FPGA core\* (not all) | 13 |
| [Zombie Revenge](#zombie-revenge) | naomi | Console, same chips\* | Console, same chips\* | Console, same chips\* | 10 |

## Parts shared by several games

| Part | Games | Level | Held against | Result | Tool |
|---|---|---|---|---|---|
| Processor, bus, DMA and timers (`cpu-33`) | 15 | **measured** | A real console's clocks (RobertPeip's timing programs, a 7502) | 757 of 873 times the same to the clock | tools/reference/zn-cpu |
| Processor, bus, DMA and timers (`cpu-50`) | 19 | **fitted** | The console's clocks, then films of two real boards for what differs at 50 MHz | The rules are the console's (757 of 873 times the same to the clock); how the ROM is read and what a load behind a store costs were chosen by films of Street Fighter EX 2 and Rival Schools | tools/reference/zn-cpu, tools/reference/zn-video |
| 3D maths (`gte`) | 34 | **same** | A real console's log (ps1-tests) | 1,150 random commands, all 64 registers the same bit for bit | tools/reference/zn-cpu/gte_log.cpp |
| How long drawing takes (`draw-time-33`) | 12 | **measured** | A real console's log (ps1-tests, gpu/bandwidth) | Ten kinds of full screen, all within 2 % | tools/reference/zn-gpu/times.cpp |
| How long drawing takes (`draw-time-11`) | 3 | **fitted** | psx-spx's measurements of the console's older graphics chip, and a film of a real Tekken board | The published times, with two choices made by the film: on it no picture of eight stages lacks its end (17,300 frames with life bars looked at); here one in about 400 still does | boards/zn/checks/playthrough.cpp |
| How long drawing takes (`draw-time-50`) | 19 | **fitted** | A film of a real ZN-2 (Street Fighter EX 2) | The console's times at the chip's own 50 MHz, with one figure (setting up a polygon) chosen by that film | tools/reference/zn-video |
| PlayStation sound unit (`spu`) | 26 | **same** | MiSTer's ZN-1 core, simulated | The same sample for sample: random voices, pitches, envelopes, sweeps, noise, echo and interrupts | tools/reference/zn-spu |
| QSound chip (`qsound`) | 8 | **same** | The chip's own program, on Jotego's DSP16 | The same sample for sample where it was run | tools/reference/zn-qsound |
| Sound processor (Z80, 8 MHz) (`qsound-z80`) | 8 | **documented** | Its maker's published timing | Not held against a board or a core |  |
| Sound board (Z80, YM2610B) (`fx1a`) | 1 | **unproven** | Nothing yet | The chip is Aaron Giles' ymfm |  |
| Sound board (MN10200, ZSG-2, TMS57002) (`zoom`) | 11 | **unproven** | Nothing independent exists: the MiSTer core's were written from MAME, as ours were | Made from MAME's knowledge of the chips |  |
| Sound board (68000, YMF271) (`raizing`) | 3 | **unproven** | Nothing independent exists: there is no core of the YMF271 | Made from the published documents and MAME's knowledge |  |
| Sound processor (C76) and sound chip (C352) (`c76`) | 3 | **documented** | Mitsubishi's manuals (MELPS 7700, 1989; M37702, 1991) | The processor has its published timing; what rings it was read out of the programs |  |
| Sound processor (H8/3002) and sound chip (C352) (`h8`) | 5 | **documented** | The processor's published timing | Not held against a board or a core |  |
| Loudness of the two sound halves (`mix-fx1b`) | 3 | **partly** | Direct recordings of two boards' demos: Fighters' Impact (youtube.com/watch?v=lJDG7zF0mHE) and RayStorm (youtube.com/watch?v=ZchahRZ1WOo) | The PlayStation's half against the Zoom's: 1.13 (0.95 to 1.2) and about 0.77, the second by loudness alone; ours is 1, as in MiSTer's FX-1B core. MAME's figure is 0.3 |  |
| Loudness of the two sound halves (`mix-gnet`) | 8 | **partly** | A direct recording of Ray Crisis's demo (youtube.com/watch?v=LmYZCiku6rU) | The PlayStation's half is 1.35 to 1.6 times the Zoom's, both fitted together to the recording (0.95 alike); ours is 1.5. MAME's figure is 0.3 |  |
| Loudness of the two sound halves (`mix-half`) | 12 | **unproven** | Nothing yet | How loud the PlayStation's half is beside the maker's is MAME's number |  |
| Time from power-on (`start-33`) | 12 | **partly** | MiSTer's whole ZN-1 core, simulated (Sonic Wings Limited, the first 0.4 seconds) | The same 3,331 register accesses in the same order | tools/reference/zn-board |
| Time from power-on (`start-11`) | 3 | **unproven** | Nothing yet | The ROMs' waits follow a console's rule |  |
| Time from power-on (`start-50`) | 6 | **unproven** | Nothing for these boards | The ROMs' waits are those the films of Street Fighter EX 2's loads gave |  |
| Time from power-on (`start-12`) | 5 | **unproven** | Nothing: 27 searches found no film of a System 12's start | The ROMs' waits are those the films of Street Fighter EX 2's loads gave |  |
| Time from power-on (`start-gnet`) | 8 | **different** | A direct recording of a real board from power on (Shikigami no Shiro) and a film of one (RayCrisis) | The logo, "Prepares the start" and the notice within 2 frames of Shikigami's | by hand: docs/ZN.md |
| The card's speed (`gnet-card`) | 8 | **fitted** | Films of two real boards (RayCrisis, Psyvariar: Revision) | 0.25 ms a command and 0.235 ms a sector: the one answer that fits both | by hand: docs/ZN.md |
| Movie decoder's speed (`mdec`) | 4 | **measured** | Five consoles' times (psx-spx), and a film of a real Tekken Tag Tournament board | The film keeps the board's pace | tools/reference/zn-video/beside.py |
| Interlaced picture (`interlace`) | 4 | **partly** | A real console's status register (TimingGPUSTAT_Vsync480i) | The fields and lines come in the same order, fields of 262 and 263 lines | tools/reference/zn-cpu |
| Size of the picture (`picture-size`) | 3 | **different** | What the program sets | One size a game, the one it is played in |  |
| The CPUs' time: caches, waits for the bus, DMA, the divider (`stv-time`) | 9 | **measured** | MiSTer's ST-V core, simulated, with a timing program of our own in place of the BIOS | 270 of the program's 344 rows are within 3 % | tools/reference/stv (timing_rom.py) |
| The start-up, and the SMPC's commands (`stv-start`) | 9 | **measured** | MiSTer's ST-V core, simulated | The BIOS's steps with Groove on Fight's cartridge come within 4 frames in 1,250 | tools/reference/stv (smpc_rom.py, --watch) |
| The sound chip and its 68000 (`stv-sound`) | 9 | **unproven** | Nothing yet | Its samples have not been compared; the 68000 starts when the core's does |  |
| The processors' time (`model2-time`) | 1 | **fitted** | Captures of two real Model 2A boards showing Virtua Fighter 2, two loops of each | Within 5 frames in every loop, for 58 to 74 seconds, but for the title screens (up to 12). One figure, the data ROM's waits, is fitted to one of the four loops | tools/reference/model2 |
| Polygons and tile maps (`model2-picture`) | 1 | **partly** | A capture of a real board's whole one-player game, eleven stages of Virtua Fighter 2 | Written from MAME's description of the board. Side by side, the same scenery, fighters, shadows and view on every stage; the capture is lighter | tools/reference/model2 |
| When a picture is shown (`model2-lag`) | 1 | **measured** | Captures of two real Model 2A boards showing Virtua Fighter 2, the camera moving | The polygons come two frames after the frame that ends with their list, over the maps of their own blank: in step with the boards in 1,302 of 1,385 pictures (94 %). Before 2026-12-28 they came at once, and the backdrop was three frames behind | tools/reference/model2 |
| The sound board: a 68000 and the Saturn's sound chip (`model2-sound`) | 1 | **fitted** | Captures of two real Model 2A boards showing Virtua Fighter 2, and one of a whole game on a third | The music keeps the boards' tempo to 0.25 ms a second, and each band's level is within 3 dB of the better capture's in the show | tools/reference/model2 |
| The board's time (`kaneko-time`) | 1 | **fitted** | A capture of a real board's attract show at 60 pictures a second, a minute of it timed | 57.123 pictures a second, where the capture shows 57.11. 342 dots and 273 lines were chosen to agree with it, and give the line rate the board is known for (15.59 kHz) | tools/reference/kaneko/capture.py |
| Sprites and background (`kaneko-picture`) | 1 | **partly** | The same capture | Written from MAME's description of the board. The title and the scenes of the attract show look the same side by side |  |
| When the sprites are shown (`kaneko-lag`) | 1 | **fitted** | Ten title screens in the same capture: the letters are sprites, the fade behind them is the palette | The sprites come two frames later than MAME has them, which puts the letters on the same two steps of the fade as on the board: red or green | tools/reference/kaneko/capture.py |
| The YM2203 (`kaneko-sound`) | 1 | **partly** | The same capture's sound | The same sounds in the same order. The chip is ymfm's |  |
| The graphics chip's picture, at 1x on the CPU (`naomi-picture`) | 34 | **same** | A real Dreamcast's frame buffer (skmp's polly2-rtl-data) | 594 of 600 scenes never seen before the same in every pixel; all 786 after the other six were put right | naomi/tests (board_pixels) |
| The NAOMI 2's picture, drawn by the graphics card (`naomi2-picture`) | 2 | **different** | Nothing: its geometry chip was read from Flycast's description of the commands | Not compared |  |
| Processor, caches and bus (`naomi-cpu`) | 36 | **measured** | A real Dreamcast's times (skmp), and shrike4-rtl's timing unit, simulated | 16 timed loops 0.9 % apart on average; 436,102 of 436,212 of a game's block times the same as the unit's | naomi/tests (cpu_time) |
| How long drawing takes (`naomi-draw-time`) | 35 | **measured** | A real Dreamcast's times over 63 scenes (skmp) | 13 % apart on average | naomi/tests (render_time_scenes) |
| How long drawing takes (`naomi-draw-time-fixed`) | 1 | **different** | Nothing | Taken as 4 ms whatever the scene holds |  |
| Sound chip (AICA) (`naomi-sound`) | 36 | **measured** | A real Dreamcast's captures of 85 programs (skmp's caique) | Its envelopes, filters and effects unit the same in every sample where a program can be lined up with the console's | naomi/tests/aica |

Their gaps:

- `cpu-33`: Runs of three or more stores to the ROM's space or the sound unit are 1 or 2 clocks short; a list of drawing commands 2 to 4; many stores to RAM up to 2.
- `cpu-33`: How long the RAM's refresh takes is half a guess (4 clocks).
- `cpu-33`: The figures are a console's: no ZN-1 or System 11 board's processor was timed.
- `cpu-50`: Nobody has published this processor's own times, and no board was timed directly.
- `cpu-50`: What a load behind a store costs is one clock here, fitted to one film; the console's is three, and why is not known.
- `draw-time-33`: Setting up a polygon, shaded pixels, lines and the texture cache's cost are estimates: the log has none of them.
- `draw-time-11`: The board's own chip (CXD8538Q) was measured nowhere: the console's older one is the nearest.
- `draw-time-11`: A piece of a texture is fetched in the 8 clocks of theory, not the 10 or 11 measured on the console.
- `draw-time-11`: Where the texture cache holds a woven texture is inferred: MiSTer's core has it otherwise, but its times were not made for this.
- `draw-time-50`: Setting up a polygon, shaded pixels, lines and the texture cache's cost rest on estimates.
- `spu`: In six places the measurements published in psx-spx are followed instead of the core.
- `spu`: Which steps the noise's rate takes is not settled (no game logged plays noise).
- `qsound`: Its three ADPCM voices were left out (no game of the seven played them).
- `qsound`: Half a sample's wait, once, when a game loads new filters.
- `qsound`: Needs the chip's ROM (dl-1425.bin); without it plain panning takes the filters' place.
- `qsound-z80`: When the sound program answers a command was not compared.
- `fx1a`: Never held against a chip or a core here, nor heard beside a real board.
- `zoom`: The ZSG-2's filters are MAME's guesses.
- `zoom`: The effects chip runs its whole program at each sample's start, so where in a sample a new coefficient lands is lost.
- `raizing`: Never held against a chip, nor heard beside a real board.
- `c76`: The sound was not held against the System 11 core's, which has it, nor heard beside a real board.
- `c76`: The C352 is made from MAME's knowledge of it.
- `c76`: Its serial ports are not there.
- `h8`: The C352 is made from MAME's knowledge of it, and was not compared.
- `h8`: The H8's watchdog, refresh and DMA are not there.
- `h8`: The serial port for tests is not there, and what an empty socket reads as is not known.
- `mix-fx1b`: Two recordings, which do not agree: whether by the boards' volume knobs, their age or the measuring is not known.
- `mix-fx1b`: G-Darius has the board's figure: no recording of its demo was found.
- `mix-gnet`: One recording of one game: the other G-Net games have its figure.
- `mix-half`: Not measured on a board.
- `start-33`: No real board's start-up was timed. The ROMs' waits follow a console's rule at the speeds the BIOS and the game set.
- `start-11`: No real board's start-up was timed: the videos begin later.
- `start-50`: No real board's start-up was timed.
- `start-12`: No real board's start-up was timed.
- `start-gnet`: The black screen before the notice is too short: 193 frames, 245 on Shikigami's board. Not explained.
- `gnet-card`: How long a flash block takes to erase is fitted to one film.
- `gnet-card`: How long the card takes over a sector written is not known: here as long as over one read..
- `gnet-card`: The watchdog's 5 seconds are MAME's number.
- `mdec`: That it counts at 50 MHz on the later boards is worked out from one film.
- `mdec`: It takes all it is given at once and answers in the time that much takes.
- `interlace`: The chip draws only the lines not on screen; the time is counted so, but the picture is drawn whole.
- `picture-size`: Screens in a finer mode than play lose columns or lines.
- `stv-time`: With both CPUs busy some mixes are more than 3 % off, writes most of all.
- `stv-time`: Writes to VDP2 RAM with the picture on that follow each other at once are up to 18 % off in some pictures.
- `stv-time`: A CPU's reads of the work RAM during its own DMA take longer than on the core in two cases (60 % and a third).
- `stv-time`: The core's memories answer at once in the simulator: the VDP1's time is without the waits for its own RAM.
- `stv-sound`: Not a sample of it has been held against the core or a board.
- `model2-time`: About 3 frames fast over the first 25 seconds of the show, at its cuts.
- `model2-time`: What the board's table of waits means is inferred; the data ROM's 5 is fitted, against what its word would say.
- `model2-time`: How far ahead the i960 fetches, and how long it takes to enter an interrupt, are guesses.
- `model2-time`: The TGP takes three ticks for every instruction, from MAME; not measured.
- `model2-time`: The geometry processor and the rasteriser take no time. The captures show no slowdown from them in fights, and can't show polygons left out.
- `model2-time`: The MiSTer core was not run beside it: its i960 has another clock and no waits, so it can't speak for the speed.
- `model2-picture`: Matched to captures of real boards by eye and by likeness at 62 x 48: not a pixel has been compared.
- `model2-picture`: The brightness is MAME's curve made as bright as one capture, by choice; the captures disagree about it.
- `model2-lag`: No button was timed on a board: the lag of 3 frames (stick, Guard) and 4 (Punch, Kick) is worked out from the pictures.
- `model2-lag`: A delay of the whole picture, polygons and maps alike, would not be seen in the captures.
- `model2-lag`: The captures are of real boards by their owners' word.
- `model2-lag`: At a cut the board shows one frame of a map half copied; that isn't made here.
- `model2-lag`: With Draw at once (off as shipped) the picture is sooner than the board's, and its backdrop out of step.
- `model2-sound`: Nobody has listened to it.
- `model2-sound`: In fights there is more above 9 kHz than in the capture (1 to 5 dB, 12 on one stage): the video's compression or ours, not known.
- `model2-sound`: That the sound RAM holds the 68000 up by nothing is fitted to the tempo.
- `kaneko-time`: The dot clock (16/3 MHz) is inferred, not measured.
- `kaneko-time`: Where in the frame the game Z80's second interrupt comes is not known; here it is MAME's line, counted from the blank.
- `kaneko-time`: No waits are made for RAM two processors share, or for the sprite chip's: whether the board has any is not known.
- `kaneko-time`: No slowdown has been timed on a board.
- `kaneko-picture`: Looked at only: not a pixel has been compared.
- `kaneko-picture`: The colours are the 4-bit values spread evenly; the board's own curve is not known.
- `kaneko-lag`: The red step comes more often on the board (8 of 10 showings, here 14 of 32): by chance, or for a reason not known.
- `kaneko-lag`: Where in the board the two frames come from is not known.
- `kaneko-lag`: Only sprites against the palette were seen: a delay of the whole picture would not show.
- `kaneko-lag`: No button was timed on a board.
- `kaneko-sound`: How loud the FM voices are beside the square waves is not proven: the capture has much less bass, perhaps from how it was recorded.
- `kaneko-sound`: Nobody has listened to it.
- `naomi-picture`: Bump maps, and what they leave behind, are not done: no scene has them.
- `naomi-picture`: Drawn by the graphics card (2x and up, or its own 1x) the picture is near, not the same.
- `naomi2-picture`: Always the graphics card's drawing, which is not the chip's to the pixel.
- `naomi2-picture`: The geometry chip (the Elan) has not been held against anything.
- `naomi-cpu`: Nothing was timed on a NAOMI or an Atomiswave: the figures are a Dreamcast's, with the NAOMI's own settings where they are known.
- `naomi-cpu`: A DMA slowing the processor down beside it, and the RAM's refresh, are not modelled.
- `naomi-cpu`: The times of the cartridge's registers and its DMA are guesses.
- `naomi-draw-time`: The user tile clip, texture cache misses by address and lists written during a drawing are not modelled.
- `naomi-draw-time-fixed`: Worked out from the scene, its busiest would take 54 ms, which cannot be: so its slowdown, if it has any, is not here.
- `naomi-sound`: What follows the digital mix (the converter, the outputs' levels) cannot be read back from a console.
- `naomi-sound`: A NAOMI's 8 MB of sound RAM where the console has 2 was not tried on one.

## Game by game

### Akatsuki Blitzkampf

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **unproven** | Nothing of this game | Its picture rests on the shared parts |  |
| Speed | **unproven** | Nothing of this game | The board's speed rests on the shared parts |  |

Shared: `naomi-picture` (same), `naomi-cpu` (measured), `naomi-draw-time` (measured), `naomi-sound` (measured).

Known gaps of its own:

- No scene of the game has been held against a board's or a console's.
- No capture of a real board has been held against it.

### Bloody Roar

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **same** | MiSTer's PlayStation core, simulated, with 2 MB | Two frames of play picked at random, and two or three before that with the 1 MB core: the same pixel for pixel | tools/reference/zn-gpu (KIND=board) |
| Speed | **unproven** | Nothing yet | The board's speed rests on the shared parts |  |

Shared: `cpu-33` (measured), `gte` (same), `draw-time-33` (measured), `spu` (same), `start-33` (partly), `raizing` (unproven), `mix-half` (unproven).

Known gaps of its own:

- No capture of a real board has been held against it.
- Its PlayStation sound was not itself compared.

### Bloody Roar 2

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **same** | MiSTer's PlayStation core, simulated, with 2 MB | Two frames of play picked at random, and two or three before that with the 1 MB core: the same pixel for pixel | tools/reference/zn-gpu (KIND=board) |
| Speed | **unproven** | Nothing yet | The board's speed rests on the shared parts |  |
| PlayStation sound | **same** | MiSTer's ZN-1 core, simulated | 4,000 samples of its play, the same sample for sample | tools/reference/zn-spu |

Shared: `cpu-33` (measured), `gte` (same), `draw-time-33` (measured), `spu` (same), `start-33` (partly), `raizing` (unproven), `mix-half` (unproven), `interlace` (partly), `mdec` (measured).

Known gaps of its own:

- No capture of a real board was found.
- It counts out waits with interrupts off and stops for good if the RAM's refresh is wrong: that is where the figure for the refresh comes from.
- Its movie shows each frame arriving in strips, as its program draws it; not seen beside a board.

### Border Down

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **unproven** | Nothing of this game | Its picture rests on the shared parts |  |
| Speed | **unproven** | Nothing of this game | The board's speed rests on the shared parts |  |

Shared: `naomi-picture` (same), `naomi-cpu` (measured), `naomi-draw-time` (measured), `naomi-sound` (measured).

Known gaps of its own:

- No scene of the game has been held against a board's or a console's.
- No capture of a real board has been held against it.

### Brave Blade

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **same** | MiSTer's PlayStation core, simulated, with 2 MB | Two frames of play picked at random, and two or three before that with the 1 MB core: the same pixel for pixel | tools/reference/zn-gpu (KIND=board) |
| Speed | **unproven** | Nothing yet | The board's speed rests on the shared parts |  |

Shared: `cpu-33` (measured), `gte` (same), `draw-time-33` (measured), `spu` (same), `start-33` (partly), `raizing` (unproven), `mix-half` (unproven).

Known gaps of its own:

- No capture of a real board has been held against it.
- Its PlayStation sound was not itself compared (it started no voice in the part logged).

### Cannon Spike

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **unproven** | Nothing of this game | Its picture rests on the shared parts |  |
| Speed | **unproven** | Nothing of this game | The board's speed rests on the shared parts |  |

Shared: `naomi-picture` (same), `naomi-cpu` (measured), `naomi-draw-time` (measured), `naomi-sound` (measured).

Known gaps of its own:

- No scene of the game has been held against a board's or a console's.
- No capture of a real board has been held against it.

### Capcom vs. SNK 2

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **unproven** | Nothing of this game | Its picture rests on the shared parts |  |
| Speed | **unproven** | Nothing of this game | The board's speed rests on the shared parts |  |

Shared: `naomi-picture` (same), `naomi-cpu` (measured), `naomi-draw-time` (measured), `naomi-sound` (measured).

Known gaps of its own:

- No scene of the game has been held against a board's or a console's.
- No capture of a real board has been held against it.

### Capcom vs. SNK 2 (Japan)

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **unproven** | Nothing of this game | Its picture rests on the shared parts |  |
| Speed | **unproven** | Nothing of this game | The board's speed rests on the shared parts |  |

Shared: `naomi-picture` (same), `naomi-cpu` (measured), `naomi-draw-time` (measured), `naomi-sound` (measured).

Known gaps of its own:

- No scene of the game has been held against a board's or a console's.
- No capture of a real board has been held against it.

### Chaos Heat

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **same** | MiSTer's PlayStation core, simulated, with 2 MB | One frame of play or more, the same pixel for pixel | tools/reference/zn-gpu (KIND=board) |
| Speed | **unproven** | Nothing yet | The board's speed rests on the shared parts |  |

Shared: `cpu-50` (fitted), `gte` (same), `draw-time-50` (fitted), `spu` (same), `zoom` (unproven), `mix-gnet` (partly), `gnet-card` (fitted), `start-gnet` (different).

Known gaps of its own:

- No capture of a real board has been held against it.
- Taito's manual (G2500885A) shows the same screens in the same order.

### Cotton 2

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **unproven** | Nothing yet | Looked at only |  |
| Speed | **unproven** | Nothing yet | Played by itself only |  |
| Music's tempo and pitch | **partly** | A capture of the Saturn version made in 2006 (Retro Core), which does not say what it was played on | The capture's tempo is 0.07 % faster than ours over 46 seconds of the first stage; its pitch is 0.19 % higher | tools/reference/stv/music.py |

Shared: `stv-time` (measured), `stv-start` (measured), `stv-sound` (unproven).

Known gaps of its own:

- No picture of it has been held against the core's.
- It has not been run beside the FPGA core.
- Not a capture of the arcade board, and that it is of a real Saturn is likely, not known.
- The first stage's music only; its samples and the balance of its voices were not compared.
- No capture of a real board has been held against it.

### Cotton Boomerang

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **unproven** | Nothing yet | Looked at only |  |
| Speed | **unproven** | Nothing yet | Played by itself only |  |

Shared: `stv-time` (measured), `stv-start` (measured), `stv-sound` (unproven).

Known gaps of its own:

- No picture of it has been held against the core's.
- It has not been run beside the FPGA core.
- No capture of a real board has been held against it.

### Crazy Taxi

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **unproven** | Nothing of this game | Its picture rests on the shared parts |  |
| Speed | **unproven** | Nothing of this game | The board's speed rests on the shared parts |  |

Shared: `naomi-picture` (same), `naomi-cpu` (measured), `naomi-draw-time` (measured), `naomi-sound` (measured).

Known gaps of its own:

- No scene of the game has been held against a board's or a console's.
- No capture of a real board has been held against it.

### Dead or Alive ++

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **same** | MiSTer's PlayStation core, simulated, with 2 MB | Two frames of play picked at random, and two or three before that with the 1 MB core: the same pixel for pixel | tools/reference/zn-gpu (KIND=board) |
| Speed | **unproven** | Nothing yet | The board's speed rests on the shared parts |  |
| PlayStation sound | **same** | MiSTer's ZN-1 core, simulated | 4,000 samples of its play, the same sample for sample | tools/reference/zn-spu |

Shared: `cpu-33` (measured), `gte` (same), `draw-time-33` (measured), `spu` (same), `start-33` (partly), `interlace` (partly).

Known gaps of its own:

- No capture of a real board has been held against it.

### Dead or Alive 2 Millennium

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **unproven** | Nothing of this game | Its picture rests on the shared parts |  |
| Speed | **unproven** | Nothing of this game | The board's speed rests on the shared parts |  |

Shared: `naomi-picture` (same), `naomi-cpu` (measured), `naomi-draw-time` (measured), `naomi-sound` (measured).

Known gaps of its own:

- No scene of the game has been held against a board's or a console's.
- No capture of a real board has been held against it.

### Dolphin Blue

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **unproven** | Nothing of this game | Its picture rests on the shared parts |  |
| Speed | **unproven** | Nothing of this game | The board's speed rests on the shared parts |  |

Shared: `naomi-picture` (same), `naomi-cpu` (measured), `naomi-draw-time` (measured), `naomi-sound` (measured).

Known gaps of its own:

- No scene of the game has been held against a board's or a console's.
- No capture of a real board has been held against it.

### Ehrgeiz

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **same** | MiSTer's PlayStation core, simulated, with 2 MB | Two frames up to their first upload, the same pixel for pixel | tools/reference/zn-gpu (KIND=board) |
| Speed | **measured** | A capture of a real board, the Japanese version (youtube.com/watch?v=G8_9Ii1xVyM) | The rankings in step for 8 seconds, within 3 frames but for a few moments | tools/reference/zn-video/beside.py |

Shared: `cpu-50` (fitted), `gte` (same), `draw-time-50` (fitted), `h8` (documented), `start-12` (unproven), `interlace` (partly).

Known gaps of its own:

- The bench can't go on after the game's uploads at the end of a frame.
- The world version here has another show, so only the rankings could be compared.

### Fighters' Impact

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **same** | MiSTer's PlayStation core, simulated, with 2 MB | Two frames of play picked at random, and two or three before that with the 1 MB core: the same pixel for pixel | tools/reference/zn-gpu (KIND=board) |
| Speed | **unproven** | Nothing yet | The board's speed rests on the shared parts |  |

Shared: `cpu-33` (measured), `gte` (same), `draw-time-33` (measured), `spu` (same), `start-33` (partly), `zoom` (unproven), `mix-fx1b` (partly).

Known gaps of its own:

- No capture of a real board has been held against it.
- Its PlayStation sound was not itself compared.

### Fighting Layer

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **measured** | MiSTer's PlayStation core, simulated, with 2 MB | Two frames from their last upload on: one the same pixel for pixel; in the other 578 of 72,737 pixels, black on both sides, differ in their mask bit | tools/reference/zn-gpu (KIND=board) |
| Speed | **measured** | A capture of a real board (youtube.com/watch?v=DArPMXcRRTA) | The opening within 5 frames for 16 seconds; the title 680 frames to the board's 684 and 686, the loads beside it 64 and 54 to 62 to 64 and 50 to 52 | tools/reference/zn-video/beside.py |

Shared: `cpu-50` (fitted), `gte` (same), `draw-time-50` (fitted), `h8` (documented), `start-12` (unproven).

Known gaps of its own:

- Its fights draw two black bars with the chip's sideways flip, which the core hasn't got.
- Fights (chosen by chance) were not compared.
- Its start-up lets the board's watchdog reset it once; the 4 seconds that takes are a guess.

### Final Fight Revenge

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **measured** | MiSTer's ST-V core, simulated | 22 frames of its attract mode, its choice of characters and a match: 9 the same pixel for pixel; up to 308 pixels of 78,848 differ on the fighters, up to 4,977 while the game replaces its title picture in sight | tools/reference/stv (--watch, --shot) |
| Speed | **measured** | MiSTer's ST-V core, simulated | Its attract mode (1,973 steps) and a match of two players with controls (1,672): the clock the same at every step, pauses a frame apart at most. Its own slowdown: in a minute of busy fighting on two stages the core loses 168 steps and this game 168, 154 of them the same ones | tools/reference/stv (--watch, --shot) |

Shared: `stv-time` (measured), `stv-start` (measured), `stv-sound` (unproven).

Known gaps of its own:

- The slowdown was compared in two fights on two stages, not on the others.
- No capture of a real board has been held against it.
- Which texel a surface shows at its edges is not as in the core; which of the two is the board's is not known.

### Fist of the North Star

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **unproven** | Nothing of this game | Its picture rests on the shared parts |  |
| Speed | **unproven** | Nothing of this game | The board's speed rests on the shared parts |  |

Shared: `naomi-picture` (same), `naomi-cpu` (measured), `naomi-draw-time` (measured), `naomi-sound` (measured).

Known gaps of its own:

- No scene of the game has been held against a board's or a console's.
- No capture of a real board has been held against it.

### Flame Gunner

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **same** | MiSTer's PlayStation core, simulated, with 2 MB | Two frames of play picked at random, and two or three before that with the 1 MB core: the same pixel for pixel | tools/reference/zn-gpu (KIND=board) |
| Speed | **unproven** | Nothing yet | The board's speed rests on the shared parts |  |
| PlayStation sound | **same** | MiSTer's ZN-1 core, simulated | 4,000 samples of its play, the same sample for sample | tools/reference/zn-spu |

Shared: `cpu-33` (measured), `gte` (same), `draw-time-33` (measured), `spu` (same), `start-33` (partly), `picture-size` (different).

Known gaps of its own:

- No capture of a real board has been held against it.
- Its title and choice of player are 640 across on the board and shown at 320.
- It crashes at the next Start if a coin goes in during some 15 frames of its title's animation. MAME does the same, so it is taken to be the program's own fault; no real board was tried.

### G-Darius

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **same** | MiSTer's PlayStation core, simulated, with 2 MB | Two frames of play picked at random, and two or three before that with the 1 MB core: the same pixel for pixel | tools/reference/zn-gpu (KIND=board) |
| Speed | **measured** | A capture of a real board (youtube.com/watch?v=eAahrg-ySRw) | The opening 6 frames fast in 45 seconds | tools/reference/zn-video/beside.py |

Shared: `cpu-33` (measured), `gte` (same), `draw-time-33` (measured), `spu` (same), `start-33` (partly), `zoom` (unproven), `mix-fx1b` (partly), `mdec` (measured), `picture-size` (different).

Known gaps of its own:

- One load is 3 frames short, give or take one: not explained.
- Play was not compared.
- Its PlayStation sound was not itself compared (it started no voice in the part logged).
- A few of its screens are 640 x 480 on the board and shown at 320 x 240.

### Groove on Fight

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **measured** | MiSTer's ST-V core, simulated | 5 frames of the choice of characters and a match: 4 the same pixel for pixel, the other but for 425 pixels of 71,680 | tools/reference/stv (--watch, --shot) |
| Speed | **measured** | MiSTer's ST-V core, simulated | From the choice of characters into a match of two players, 1,932 steps: every one as long as the core's | tools/reference/stv (--watch, --shot) |

Shared: `stv-time` (measured), `stv-start` (measured), `stv-sound` (unproven).

Known gaps of its own:

- One pause in the menus takes 2 frames here and 9 on the core.
- Matches past the first 10 seconds, and other stages, have not been compared.
- No capture of a real board has been held against it.

### Guardian Force

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **unproven** | Nothing yet | Looked at only |  |
| Speed | **unproven** | Nothing yet | Played by itself only |  |

Shared: `stv-time` (measured), `stv-start` (measured), `stv-sound` (unproven).

Known gaps of its own:

- No picture of it has been held against the core's.
- It has not been run beside the FPGA core.
- No capture of a real board has been held against it.

### Guilty Gear Isuka

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **unproven** | Nothing of this game | Its picture rests on the shared parts |  |
| Speed | **unproven** | Nothing of this game | The board's speed rests on the shared parts |  |

Shared: `naomi-picture` (same), `naomi-cpu` (measured), `naomi-draw-time` (measured), `naomi-sound` (measured).

Known gaps of its own:

- No scene of the game has been held against a board's or a console's.
- No capture of a real board has been held against it.

### Guilty Gear XX

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **unproven** | Nothing of this game | Its picture rests on the shared parts |  |
| Speed | **unproven** | Nothing of this game | The board's speed rests on the shared parts |  |

Shared: `naomi-picture` (same), `naomi-cpu` (measured), `naomi-draw-time` (measured), `naomi-sound` (measured).

Known gaps of its own:

- No scene of the game has been held against a board's or a console's.
- No capture of a real board has been held against it.

### Guilty Gear XX Accent Core

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **unproven** | Nothing of this game | Its picture rests on the shared parts |  |
| Speed | **unproven** | Nothing of this game | The board's speed rests on the shared parts |  |

Shared: `naomi-picture` (same), `naomi-cpu` (measured), `naomi-draw-time` (measured), `naomi-sound` (measured).

Known gaps of its own:

- No scene of the game has been held against a board's or a console's.
- No capture of a real board has been held against it.

### Heavy Unit

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **partly** | A capture of a real board's attract show | The title and the demos look the same side by side |  |
| Speed | **partly** | A capture of a real board's attract show | The same number of pictures a second | tools/reference/kaneko/capture.py |

Shared: `kaneko-time` (fitted), `kaneko-picture` (partly), `kaneko-lag` (fitted), `kaneko-sound` (partly).

Known gaps of its own:

- The later stages were looked at, not compared with a board.
- The demos last a different time at every showing, on the board too, so they can't be timed against each other.
- Slowdown in busy scenes has not been compared.
- Held against one capture of a real board, of the Japanese version's attract show. The FPGA core (rm-KanekoPandora) was read, not run.
- Only the World version is here.

### Ikaruga

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **unproven** | Nothing of this game | Its picture rests on the shared parts |  |
| Speed | **unproven** | Nothing of this game | The board's speed rests on the shared parts |  |

Shared: `naomi-picture` (same), `naomi-cpu` (measured), `naomi-draw-time` (measured), `naomi-sound` (measured).

Known gaps of its own:

- No scene of the game has been held against a board's or a console's.
- No capture of a real board has been held against it.

### Initial D

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **unproven** | Nothing of this game | Its picture rests on the shared parts |  |
| Speed | **unproven** | Nothing of this game | The board's speed rests on the shared parts |  |

Shared: `naomi2-picture` (different), `naomi-cpu` (measured), `naomi-draw-time` (measured), `naomi-sound` (measured).

Known gaps of its own:

- No scene of the game has been held against a board's or a console's.
- No capture of a real board has been held against it.

### Lupin the Third: The Shooting

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **unproven** | Nothing of this game | Its picture rests on the shared parts |  |
| Speed | **unproven** | Nothing of this game | The board's speed rests on the shared parts |  |

Shared: `naomi-picture` (same), `naomi-cpu` (measured), `naomi-draw-time` (measured), `naomi-sound` (measured).

Known gaps of its own:

- No scene of the game has been held against a board's or a console's.
- No capture of a real board has been held against it.

### Marvel vs. Capcom 2

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **partly** | A real Dreamcast's frame buffer, from the Dreamcast version of the game | A scene of a fight, the same pixel for pixel | naomi/tests (board_pixels) |
| Speed | **partly** | A real Dreamcast's time for a scene of the Dreamcast version | Drawing the scene takes 7.2 ms here and 8.25 on the console | naomi/tests (render_time_scenes) |

Shared: `naomi-picture` (same), `naomi-cpu` (measured), `naomi-draw-time` (measured), `naomi-sound` (measured).

Known gaps of its own:

- One scene, and not of the arcade version.
- One scene; its slowdown has not been held against a board's.

### Melty Blood Actress Again

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **unproven** | Nothing of this game | Its picture rests on the shared parts |  |
| Speed | **unproven** | Nothing of this game | The board's speed rests on the shared parts |  |

Shared: `naomi-picture` (same), `naomi-cpu` (measured), `naomi-draw-time` (measured), `naomi-sound` (measured).

Known gaps of its own:

- No scene of the game has been held against a board's or a console's.
- No capture of a real board has been held against it.

### Metal Slug 6

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **unproven** | Nothing of this game | Its picture rests on the shared parts |  |
| Speed | **unproven** | Nothing of this game | The board's speed rests on the shared parts |  |

Shared: `naomi-picture` (same), `naomi-cpu` (measured), `naomi-draw-time` (measured), `naomi-sound` (measured).

Known gaps of its own:

- No scene of the game has been held against a board's or a console's.
- No capture of a real board has been held against it.

### NeoGeo Battle Coliseum

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **unproven** | Nothing of this game | Its picture rests on the shared parts |  |
| Speed | **unproven** | Nothing of this game | The board's speed rests on the shared parts |  |

Shared: `naomi-picture` (same), `naomi-cpu` (measured), `naomi-draw-time` (measured), `naomi-sound` (measured).

Known gaps of its own:

- No scene of the game has been held against a board's or a console's.
- No capture of a real board has been held against it.

### Night Raid

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **same** | MiSTer's PlayStation core, simulated, with 2 MB | One frame of play or more, the same pixel for pixel | tools/reference/zn-gpu (KIND=board) |
| Speed | **unproven** | Nothing yet | The board's speed rests on the shared parts |  |

Shared: `cpu-50` (fitted), `gte` (same), `draw-time-50` (fitted), `spu` (same), `zoom` (unproven), `mix-gnet` (partly), `gnet-card` (fitted), `start-gnet` (different).

Known gaps of its own:

- No capture of a real board has been held against it.

### Plasma Sword

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **same** | MiSTer's PlayStation core, simulated, with 2 MB | Two frames of play picked at random, and two or three before that with the 1 MB core: the same pixel for pixel | tools/reference/zn-gpu (KIND=board) |
| Speed | **unproven** | Nothing yet | The board's speed rests on the shared parts |  |
| PlayStation sound | **same** | MiSTer's ZN-1 core, simulated | 4,000 samples of its play, the same sample for sample | tools/reference/zn-spu |
| QSound | **same** | The chip's own program, on Jotego's DSP16 | 60,000 samples from its first note, the same sample for sample | tools/reference/zn-qsound |

Shared: `cpu-50` (fitted), `gte` (same), `draw-time-50` (fitted), `spu` (same), `start-50` (unproven), `qsound` (same), `qsound-z80` (documented), `mix-half` (unproven).

Known gaps of its own:

- No capture of a real board has been held against it.

### Power Stone 2

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **unproven** | Nothing of this game | Its picture rests on the shared parts |  |
| Speed | **unproven** | Nothing of this game | The board's speed rests on the shared parts |  |

Shared: `naomi-picture` (same), `naomi-cpu` (measured), `naomi-draw-time` (measured), `naomi-sound` (measured).

Known gaps of its own:

- No scene of the game has been held against a board's or a console's.
- No capture of a real board has been held against it.

### Project Justice

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **unproven** | Nothing of this game | Its picture rests on the shared parts |  |
| Speed | **unproven** | Nothing of this game | The board's speed rests on the shared parts |  |

Shared: `naomi-picture` (same), `naomi-cpu` (measured), `naomi-draw-time` (measured), `naomi-sound` (measured).

Known gaps of its own:

- No scene of the game has been held against a board's or a console's.
- No capture of a real board has been held against it.

### Psychic Force

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **same** | MiSTer's PlayStation core, simulated, with 2 MB | Two frames, the same pixel for pixel | tools/reference/zn-gpu (KIND=board) |
| Speed | **unproven** | Nothing yet | The board's speed rests on the shared parts |  |

Shared: `cpu-33` (measured), `gte` (same), `draw-time-33` (measured), `spu` (same), `start-33` (partly), `fx1a` (unproven), `mix-half` (unproven).

Known gaps of its own:

- Of two more, picked at random, one drew nothing and the other the bench could not finish (it stops at an upload).
- No capture of a real board has been held against it.
- Its PlayStation sound was not itself compared.

### Psyvariar 2

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **unproven** | Nothing of this game | Its picture rests on the shared parts |  |
| Speed | **unproven** | Nothing of this game | The board's speed rests on the shared parts |  |

Shared: `naomi-picture` (same), `naomi-cpu` (measured), `naomi-draw-time` (measured), `naomi-sound` (measured).

Known gaps of its own:

- No scene of the game has been held against a board's or a console's.
- No capture of a real board has been held against it.

### Psyvariar: Medium Unit

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **same** | MiSTer's PlayStation core, simulated, with 2 MB | One frame of play or more, the same pixel for pixel | tools/reference/zn-gpu (KIND=board) |
| Speed | **unproven** | Nothing yet | The board's speed rests on the shared parts |  |

Shared: `cpu-50` (fitted), `gte` (same), `draw-time-50` (fitted), `spu` (same), `zoom` (unproven), `mix-gnet` (partly), `gnet-card` (fitted), `start-gnet` (different).

Known gaps of its own:

- No capture of a real board has been held against it.

### Psyvariar: Revision

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **measured** | MiSTer's PlayStation core, simulated, with 2 MB | One frame of play or more; 2 to 7 pixels of some thousands differ | tools/reference/zn-gpu (KIND=board) |
| Speed | **measured** | A direct recording of a real board (youtube.com/watch?v=2tj5OfSwtEQ) | The whole show takes 5,806 to 5,816 frames, 5,791 on the board: 0.3 to 0.4 % slow | by hand: docs/ZN.md |

Shared: `cpu-50` (fitted), `gte` (same), `draw-time-50` (fitted), `spu` (same), `zoom` (unproven), `mix-gnet` (partly), `gnet-card` (fitted), `start-gnet` (different).

Known gaps of its own:

- The pixels are at the picture's left edge: not explained.
- The 15 to 25 frames are not explained.

### Puyo Puyo Sun

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **unproven** | Nothing yet | Looked at only |  |
| Speed | **unproven** | Nothing yet | Played by itself only |  |

Shared: `stv-time` (measured), `stv-start` (measured), `stv-sound` (unproven).

Known gaps of its own:

- No picture of it has been held against the core's.
- It has not been run beside the FPGA core.
- No capture of a real board has been held against it.

### Radiant Silvergun

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **measured** | MiSTer's ST-V core, simulated | 29 frames at the same step, from the tutorial to stage 3A's boss and in the rankings, title and story: 18 the same pixel for pixel, 10 but for 1 to 331 pixels of 78,848 on turned and scaled sprites, one a step of its fade apart | tools/reference/stv (--watch, --shot) |
| Speed | **measured** | MiSTer's ST-V core, simulated | From power on to the counter's 9740: about 1,000 steps of stage 3A alike without exception, until the ship is lost, and the rankings, title and story after it; menus and loading within a frame. With continues, through the boss into the next area: 5,900 frames, the same random numbers in the same order; the boss's explosion, where the board slows down, 292 steps for the core's 294 | tools/reference/stv (--watch, --shot) |
| Music's tempo and pitch | **partly** | The game's official soundtrack CD of 1998 (Return, original version) | The CD's tempo is 0.06 to 0.32 % slower than ours over four stretches of 12 to 32 seconds; the pitch is the same to 0.01 % | tools/reference/stv/music.py |

Shared: `stv-time` (measured), `stv-start` (measured), `stv-sound` (unproven).

Known gaps of its own:

- The slowdown in the boss's explosion begins a frame later than the core's.
- Every stage but the first has not been compared.
- What the CD was recorded from is not known.
- The 0.06 to 0.32 % in the tempo is not explained.
- One piece of music only; its samples and the balance of its voices were not compared.
- No capture of a real board has been held against it.

### RayCrisis

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **same** | MiSTer's PlayStation core, simulated, with 2 MB | One frame of play or more, the same pixel for pixel | tools/reference/zn-gpu (KIND=board) |
| Speed | **measured** | A camera on a real board's monitor (youtube.com/watch?v=mYIJSpaTh_s) | The opening's scenes each within a frame or two for 18 seconds | by hand: docs/ZN.md |

Shared: `cpu-50` (fitted), `gte` (same), `draw-time-50` (fitted), `spu` (same), `zoom` (unproven), `mix-gnet` (partly), `gnet-card` (fitted), `start-gnet` (different).

Known gaps of its own:

- "Prepares the start" takes 13.9 seconds here and 15.95 there, the black after it 3.1 and 4.74. That film was taken just after the card was copied in, so it may show more than an ordinary start.
- Play was not compared.

### RayStorm

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **same** | MiSTer's PlayStation core, simulated, with 2 MB | Two frames of play picked at random, and two or three before that with the 1 MB core: the same pixel for pixel | tools/reference/zn-gpu (KIND=board) |
| Speed | **measured** | A capture of a real board (youtube.com/watch?v=ZchahRZ1WOo) | The opening 5 frames slow in 36 seconds; 115 frames missed in 25 busy seconds, 116 on the board | tools/reference/zn-video/beside.py |
| PlayStation sound | **same** | MiSTer's ZN-1 core, simulated | 4,000 samples of its play, the same sample for sample | tools/reference/zn-spu |

Shared: `cpu-33` (measured), `gte` (same), `draw-time-33` (measured), `spu` (same), `start-33` (partly), `zoom` (unproven), `mix-fx1b` (partly), `mdec` (measured).

Known gaps of its own:

- The 5 frames are not explained.
- Play was not compared.
- A board with a blank EEPROM is started again once, at frame 1000, as an operator would.

### Rival Schools

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **same** | MiSTer's PlayStation core, simulated, with 2 MB | Two frames of play picked at random, and two or three before that with the 1 MB core: the same pixel for pixel | tools/reference/zn-gpu (KIND=board) |
| Speed | **measured** | A film of a real board's screen (youtube.com/watch?v=yCV-3JZD8d8) | Its attract show within 3 frames for 50 seconds | tools/reference/zn-video/compare.py |
| QSound | **same** | The chip's own program, on Jotego's DSP16 | 60,000 samples from its first note, the same sample for sample | tools/reference/zn-qsound |

Shared: `cpu-50` (fitted), `gte` (same), `draw-time-50` (fitted), `spu` (same), `start-50` (unproven), `qsound` (same), `qsound-z80` (documented), `mix-half` (unproven), `interlace` (partly).

Known gaps of its own:

- What a load behind a store costs on every 50 MHz board was chosen by this film, so it is not independent proof.
- Its PlayStation sound was not itself compared (it started no voice in the part logged).

### Samurai Shodown VI

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **unproven** | Nothing of this game | Its picture rests on the shared parts |  |
| Speed | **unproven** | Nothing of this game | The board's speed rests on the shared parts |  |

Shared: `naomi-picture` (same), `naomi-cpu` (measured), `naomi-draw-time` (measured), `naomi-sound` (measured).

Known gaps of its own:

- No scene of the game has been held against a board's or a console's.
- No capture of a real board has been held against it.

### Senko no Ronde

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **unproven** | Nothing of this game | Its picture rests on the shared parts |  |
| Speed | **unproven** | Nothing of this game | The board's speed rests on the shared parts |  |

Shared: `naomi-picture` (same), `naomi-cpu` (measured), `naomi-draw-time` (measured), `naomi-sound` (measured).

Known gaps of its own:

- No scene of the game has been held against a board's or a console's.
- No capture of a real board has been held against it.

### Shienryu

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **unproven** | Nothing yet | Looked at only |  |
| Speed | **measured** | MiSTer's ST-V core, simulated | Stage 1, 3,263 steps: the same four pauses, a frame apart at most; the work in a frame within 0.6 % (first CPU) and 1.8 % (second) | tools/reference/stv (--watch, --shot) |
| Music's tempo and pitch | **partly** | A capture of the Saturn version made in 2006 (Retro Core), which does not say what it was played on | The capture's tempo is 0.04 % slower than ours over 12 seconds of the first stage; the pitch is the same to 0.01 % | tools/reference/stv/music.py |

Shared: `stv-time` (measured), `stv-start` (measured), `stv-sound` (unproven).

Known gaps of its own:

- No picture of it has been held against the core's.
- Stages after the first have not been compared.
- Not a capture of the arcade board, and that it is of a real Saturn is likely, not known.
- 12 seconds is the longest stretch that matches without a break; its samples and the balance of its voices were not compared.
- No capture of a real board has been held against it.

### Shikigami no Shiro

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **same** | MiSTer's PlayStation core, simulated, with 2 MB | One frame of play or more, the same pixel for pixel | tools/reference/zn-gpu (KIND=board) |
| Speed | **partly** | A direct recording of a real board from power on (youtube.com/watch?v=V2F-Mld4ONc) | The start-up's stages within 2 frames but one (the black screen before the notice, 52 frames short) | by hand: docs/ZN.md |

Shared: `cpu-50` (fitted), `gte` (same), `draw-time-50` (fitted), `spu` (same), `zoom` (unproven), `mix-gnet` (partly), `gnet-card` (fitted), `start-gnet` (different).

Known gaps of its own:

- Its show and play were not compared.

### Sonic Wings Limited

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **same** | MiSTer's PlayStation core, simulated, with 2 MB | Two frames of play picked at random, and two or three before that with the 1 MB core: the same pixel for pixel | tools/reference/zn-gpu (KIND=board) |
| Speed | **unproven** | Nothing yet | The board's speed rests on the shared parts |  |
| PlayStation sound | **same** | MiSTer's ZN-1 core, simulated | 4,000 samples of its play, the same sample for sample | tools/reference/zn-spu |

Shared: `cpu-33` (measured), `gte` (same), `draw-time-33` (measured), `spu` (same), `start-33` (partly).

Known gaps of its own:

- No capture of a real board has been held against it.
- Its opening comes at frame 815 here; no board says whether that is right (MAME, which leaves the ROMs' waits out, has it at 405).

### Soukyugurentai

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **unproven** | Nothing yet | Looked at only |  |
| Speed | **unproven** | Nothing yet | Played by itself only |  |

Shared: `stv-time` (measured), `stv-start` (measured), `stv-sound` (unproven).

Known gaps of its own:

- No picture of it has been held against the core's.
- It has not been run beside the FPGA core.
- No capture of a real board has been held against it.

### Soul Edge

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **same** | MiSTer's System 11 core, simulated, with the board's 2 MB | Two frames, the same pixel for pixel | tools/reference/zn-gpu (KIND=old) |
| Speed | **measured** | A capture of a real board (youtube.com/watch?v=_oXDD82NtbY) | The opening within 2 frames for 14 seconds, the rankings within 2 for 5, the show's next round within 6 for 10 | tools/reference/zn-video/beside.py |

Shared: `cpu-33` (measured), `gte` (same), `draw-time-11` (fitted), `c76` (documented), `start-11` (unproven).

Known gaps of its own:

- Fights were not compared.

### Soulcalibur

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **same** | MiSTer's PlayStation core, simulated, with 2 MB | A frame of play, the same pixel for pixel, all textures in place | tools/reference/zn-gpu (KIND=board) |
| Speed | **measured** | A capture its maker calls real hardware (youtube.com/watch?v=Rbb7J34AAfg) | The attract show, loads and all, slips 2.5 frames in 56 seconds | tools/reference/zn-video/beside.py |

Shared: `cpu-50` (fitted), `gte` (same), `draw-time-50` (fitted), `h8` (documented), `start-12` (unproven).

Known gaps of its own:

- In three quarters of the moments the scenes look alike for too long to say to the frame.

### Space Invaders Anniversary

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **same** | MiSTer's PlayStation core, simulated, with 2 MB | One frame of play or more, the same pixel for pixel | tools/reference/zn-gpu (KIND=board) |
| Speed | **unproven** | Nothing yet | The board's speed rests on the shared parts |  |

Shared: `cpu-50` (fitted), `gte` (same), `draw-time-50` (fitted), `spu` (same), `zoom` (unproven), `mix-gnet` (partly), `gnet-card` (fitted), `start-gnet` (different).

Known gaps of its own:

- No capture of a real board has been held against it.
- Fire or Start pressed in the very frame of Left or Right, where the cabinet is chosen, makes the board start again: by its own program, read, which starts two films at once and runs out of memory. Left as it is, but not tried on a real board.

### Star Gladiator

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **same** | MiSTer's PlayStation core, simulated, with 2 MB | Two frames of play picked at random, and two or three before that with the 1 MB core: the same pixel for pixel | tools/reference/zn-gpu (KIND=board) |
| Speed | **unproven** | Nothing yet | The board's speed rests on the shared parts |  |

Shared: `cpu-33` (measured), `gte` (same), `draw-time-33` (measured), `spu` (same), `start-33` (partly), `qsound` (same), `qsound-z80` (documented), `mix-half` (unproven).

Known gaps of its own:

- No capture of a real board has been held against it.
- Its QSound and PlayStation sound were not themselves among the games compared: they rest on the chips' comparisons.

### Street Fighter EX Plus

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **same** | MiSTer's PlayStation core, simulated, with 2 MB | Two frames of play picked at random, and two or three before that with the 1 MB core: the same pixel for pixel | tools/reference/zn-gpu (KIND=board) |
| Speed | **measured** | A capture of a real board (youtube.com/watch?v=EEh08VcO6do) | The opening in step within a frame for 32 seconds | tools/reference/zn-video/beside.py |
| PlayStation sound | **same** | MiSTer's ZN-1 core, simulated | 4,000 samples of its play, the same sample for sample | tools/reference/zn-spu |
| QSound | **same** | The chip's own program, on Jotego's DSP16 | 60,000 samples from its first note, the same sample for sample | tools/reference/zn-qsound |

Shared: `cpu-33` (measured), `gte` (same), `draw-time-33` (measured), `spu` (same), `start-33` (partly), `qsound` (same), `qsound-z80` (documented), `mix-half` (unproven).

Known gaps of its own:

- Fights were not compared.
- Its program has a race at the end of its first screen: a sound transfer ends some 180 clocks clear of it here, and the game would stop there if it didn't.

### Street Fighter EX2 Plus

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **same** | MiSTer's PlayStation core, simulated, with 2 MB | Two frames of play picked at random, and two or three before that with the 1 MB core: the same pixel for pixel | tools/reference/zn-gpu (KIND=board) |
| Speed | **measured** | A film of a real board, by hand (youtube.com/watch?v=oASsP6-x3IE), and a direct recording of Street Fighter EX 2 (4Gl7uU63VWA) | From the first notice to the title some 18 frames short in 1,467; EX 2's opening scenes within 8 frames in 250 | tools/reference/zn-video/compare.py |
| PlayStation sound | **same** | MiSTer's ZN-1 core, simulated | 4,000 samples of its play, the same sample for sample | tools/reference/zn-spu |
| QSound | **same** | The chip's own program, on Jotego's DSP16 | 60,000 samples from its first note, the same sample for sample | tools/reference/zn-qsound |

Shared: `cpu-50` (fitted), `gte` (same), `draw-time-50` (fitted), `spu` (same), `start-50` (unproven), `qsound` (same), `qsound-z80` (documented), `mix-half` (unproven).

Known gaps of its own:

- In EX 2 the loads before the title and before the demo fight are some 10 and 9 frames short: not explained.
- Fights were not compared.

### Street Fighter Zero 3 Upper

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **unproven** | Nothing of this game | Its picture rests on the shared parts |  |
| Speed | **unproven** | Nothing of this game | The board's speed rests on the shared parts |  |

Shared: `naomi-picture` (same), `naomi-cpu` (measured), `naomi-draw-time` (measured), `naomi-sound` (measured).

Known gaps of its own:

- No scene of the game has been held against a board's or a console's.
- No capture of a real board has been held against it.

### Strider 2

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **same** | MiSTer's PlayStation core, simulated | Two or three frames of play, the same pixel for pixel | tools/reference/zn-gpu |
| Speed | **partly** | A film by hand at 30 frames a second (youtube.com/watch?v=rLB0eCE-zzM) | Looked at, but too coarse to measure from | tools/reference/zn-video |
| PlayStation sound | **same** | MiSTer's ZN-1 core, simulated | 4,000 samples of its play, the same sample for sample | tools/reference/zn-spu |
| QSound | **same** | The chip's own program, on Jotego's DSP16 | 60,000 samples from its first note, the same sample for sample | tools/reference/zn-qsound |

Shared: `cpu-50` (fitted), `gte` (same), `draw-time-50` (fitted), `spu` (same), `start-50` (unproven), `qsound` (same), `qsound-z80` (documented), `mix-half` (unproven), `picture-size` (different).

Known gaps of its own:

- The core has 1 MB of picture memory, so both sides were run with 1 MB.
- The mask test of uploads and copies was left out (unfinished in the core).
- No usable capture of a real board.
- Its title and the scenes between stages are 512 x 480 on the board and shown at 320 x 240.
- Its picture was not compared with 2 MB: the bench could not finish either frame picked (it stops at an upload).

### Tech Romancer

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **same** | MiSTer's PlayStation core, simulated, with 2 MB | Two frames of play picked at random, and two or three before that with the 1 MB core: the same pixel for pixel | tools/reference/zn-gpu (KIND=board) |
| Speed | **unproven** | Nothing yet | The board's speed rests on the shared parts |  |
| QSound | **same** | The chip's own program, on Jotego's DSP16 | 60,000 samples from its first note, the same sample for sample | tools/reference/zn-qsound |

Shared: `cpu-50` (fitted), `gte` (same), `draw-time-50` (fitted), `spu` (same), `start-50` (unproven), `qsound` (same), `qsound-z80` (documented), `mix-half` (unproven).

Known gaps of its own:

- No capture of a real board has been held against it.
- Its PlayStation sound was not itself compared (it started no voice in the part logged).

### Tekken

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **measured** | MiSTer's System 11 core, simulated, with the board's 2 MB | Two frames, one the same pixel for pixel; in the other 2,550 of 33,570 pixels differ | tools/reference/zn-gpu (KIND=old) |
| Speed | **measured** | A capture of a real board (youtube.com/watch?v=akOyAW4w2c8) | One film (Kazuya's) within 6 frames for 9 seconds | tools/reference/zn-video/beside.py |

Shared: `cpu-33` (measured), `gte` (same), `draw-time-11` (fitted), `c76` (documented), `start-11` (unproven).

Known gaps of its own:

- The core never dithers, though the game asks for it there: with that request taken out the frame is the same. Here it is dithered.
- Only 9 seconds; fights were not compared.

### Tekken 2

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **same** | MiSTer's System 11 core, simulated, with the board's 2 MB | Two frames, the same pixel for pixel | tools/reference/zn-gpu (KIND=old) |
| Speed | **unproven** | Nothing yet | The board's speed rests on the shared parts |  |

Shared: `cpu-33` (measured), `gte` (same), `draw-time-11` (fitted), `c76` (documented), `start-11` (unproven).

Known gaps of its own:

- No capture of a real board has been looked for.

### Tekken 3

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **same** | MiSTer's PlayStation core, simulated, with 2 MB | A frame of play, the same pixel for pixel, all textures in place | tools/reference/zn-gpu (KIND=board) |
| Speed | **measured** | A capture of a real board (youtube.com/watch?v=gS2ozrukDP8) | The opening slips 3 frames in 59 seconds | tools/reference/zn-video/beside.py |

Shared: `cpu-50` (fitted), `gte` (same), `draw-time-50` (fitted), `h8` (documented), `start-12` (unproven).

Known gaps of its own:

- Demo fights (chosen by chance) and loads in play were not compared.

### Tekken Tag Tournament

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **same** | MiSTer's PlayStation core, simulated, with 2 MB | A frame of play, the same pixel for pixel, all textures in place | tools/reference/zn-gpu (KIND=board) |
| Speed | **measured** | A capture of a real board (youtube.com/watch?v=kDdWJfF9m5U) | The film, the title and the first fight's start slip 2.4 frames in 19 seconds | tools/reference/zn-video/beside.py |

Shared: `cpu-50` (fitted), `gte` (same), `draw-time-50` (fitted), `h8` (documented), `start-12` (unproven), `mdec` (measured).

Known gaps of its own:

- In the capture's first 2 seconds the two drift by about ten frames: not explained.
- The movie decoder's clock was worked out from this film, so the film's pace is not independent proof.

### Tetris: The Grand Master

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **same** | MiSTer's PlayStation core, simulated, with 2 MB | Two frames of play picked at random, and two or three before that with the 1 MB core: the same pixel for pixel | tools/reference/zn-gpu (KIND=board) |
| Speed | **unproven** | Nothing yet | The board's speed rests on the shared parts |  |
| QSound | **same** | The chip's own program, on Jotego's DSP16 | 60,000 samples from its first note, the same sample for sample | tools/reference/zn-qsound |

Shared: `cpu-50` (fitted), `gte` (same), `draw-time-50` (fitted), `spu` (same), `start-50` (unproven), `qsound` (same), `qsound-z80` (documented), `mix-half` (unproven).

Known gaps of its own:

- No capture of a real board has been held against it.
- Its PlayStation sound was not itself compared (it started no voice in the part logged).
- The game is played by its frame counts, so a capture of a board would be worth more here than anywhere.

### The House of the Dead 2

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **unproven** | Nothing of this game | Its picture rests on the shared parts |  |
| Speed | **unproven** | Nothing of this game | The board's speed rests on the shared parts |  |

Shared: `naomi-picture` (same), `naomi-cpu` (measured), `naomi-draw-time` (measured), `naomi-sound` (measured).

Known gaps of its own:

- No scene of the game has been held against a board's or a console's.
- No capture of a real board has been held against it.

### The King of Fighters Neowave

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **unproven** | Nothing of this game | Its picture rests on the shared parts |  |
| Speed | **unproven** | Nothing of this game | The board's speed rests on the shared parts |  |

Shared: `naomi-picture` (same), `naomi-cpu` (measured), `naomi-draw-time` (measured), `naomi-sound` (measured).

Known gaps of its own:

- No scene of the game has been held against a board's or a console's.
- No capture of a real board has been held against it.

### The King of Fighters XI

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **unproven** | Nothing of this game | Its picture rests on the shared parts |  |
| Speed | **unproven** | Nothing of this game | The board's speed rests on the shared parts |  |

Shared: `naomi-picture` (same), `naomi-cpu` (measured), `naomi-draw-time` (measured), `naomi-sound` (measured).

Known gaps of its own:

- No scene of the game has been held against a board's or a console's.
- No capture of a real board has been held against it.

### The Rumble Fish

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **unproven** | Nothing of this game | Its picture rests on the shared parts |  |
| Speed | **unproven** | Nothing of this game | The board's speed rests on the shared parts |  |

Shared: `naomi-picture` (same), `naomi-cpu` (measured), `naomi-draw-time` (measured), `naomi-sound` (measured).

Known gaps of its own:

- No scene of the game has been held against a board's or a console's.
- No capture of a real board has been held against it.

### The Rumble Fish 2

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **unproven** | Nothing of this game | Its picture rests on the shared parts |  |
| Speed | **unproven** | Nothing of this game | The board's speed rests on the shared parts |  |

Shared: `naomi-picture` (same), `naomi-cpu` (measured), `naomi-draw-time` (measured), `naomi-sound` (measured).

Known gaps of its own:

- No scene of the game has been held against a board's or a console's.
- No capture of a real board has been held against it.

### The Typing of the Dead

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **unproven** | Nothing of this game | Its picture rests on the shared parts |  |
| Speed | **unproven** | Nothing of this game | The board's speed rests on the shared parts |  |

Shared: `naomi-picture` (same), `naomi-cpu` (measured), `naomi-draw-time` (measured), `naomi-sound` (measured).

Known gaps of its own:

- No scene of the game has been held against a board's or a console's.
- No capture of a real board has been held against it.

### Trizeal

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **unproven** | Nothing of this game | Its picture rests on the shared parts |  |
| Speed | **unproven** | Nothing of this game | The board's speed rests on the shared parts |  |

Shared: `naomi-picture` (same), `naomi-cpu` (measured), `naomi-draw-time` (measured), `naomi-sound` (measured).

Known gaps of its own:

- No scene of the game has been held against a board's or a console's.
- No capture of a real board has been held against it.

### Under Defeat

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **unproven** | Nothing of this game | Its picture rests on the shared parts |  |
| Speed | **unproven** | Nothing of this game | The board's speed rests on the shared parts |  |

Shared: `naomi-picture` (same), `naomi-cpu` (measured), `naomi-draw-time` (measured), `naomi-sound` (measured).

Known gaps of its own:

- No scene of the game has been held against a board's or a console's.
- No capture of a real board has been held against it.

### Virtua Fighter 2

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **partly** | A capture of a real board's whole one-player game | The start of a round on each of its eleven stages side by side: the same but for the brightness | tools/reference/model2 |
| Speed | **fitted** | Captures of two real boards' attract shows, and of play on a third | Within 5 frames through each loop of the show, but for the title screens (up to 12); next to no slowdown in fights, there (one capture) or here | tools/reference/model2 |

Shared: `model2-time` (fitted), `model2-picture` (partly), `model2-lag` (measured), `model2-sound` (fitted).

Known gaps of its own:

- The credits, name entry and the test menu were looked at, not compared closely.
- A fourth capture repeats pictures more often than its rates explain; why is not known.
- The time from power on, and the loads between a player's fights, have not been timed.
- Held against captures of real boards only, not against a core or an emulator.
- The brightness: three captures give three answers, and how their boards were set is not known; ours is as the second, by choice.
- The training mode's frame data is measured in the port; no published table of this game was found to hold it against.

### Virtua Fighter 4 Final Tuned

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **unproven** | Nothing of this game | Its picture rests on the shared parts |  |
| Speed | **unproven** | Nothing of this game | The board's speed rests on the shared parts |  |

Shared: `naomi2-picture` (different), `naomi-cpu` (measured), `naomi-draw-time-fixed` (different), `naomi-sound` (measured).

Known gaps of its own:

- No scene of the game has been held against a board's or a console's.
- No capture of a real board has been held against it.

### Virtua Tennis 2

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **unproven** | Nothing of this game | Its picture rests on the shared parts |  |
| Speed | **unproven** | Nothing of this game | The board's speed rests on the shared parts |  |

Shared: `naomi-picture` (same), `naomi-cpu` (measured), `naomi-draw-time` (measured), `naomi-sound` (measured).

Known gaps of its own:

- No scene of the game has been held against a board's or a console's.
- No capture of a real board has been held against it.

### XII Stag

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **same** | MiSTer's PlayStation core, simulated, with 2 MB | One frame of play or more, the same pixel for pixel | tools/reference/zn-gpu (KIND=board) |
| Speed | **unproven** | Nothing yet | The board's speed rests on the shared parts |  |

Shared: `cpu-50` (fitted), `gte` (same), `draw-time-50` (fitted), `spu` (same), `zoom` (unproven), `mix-gnet` (partly), `gnet-card` (fitted), `start-gnet` (different).

Known gaps of its own:

- No capture of a real board has been held against it.

### Zombie Revenge

| | Level | Held against | Result | Tool |
|---|---|---|---|---|
| Picture | **unproven** | Nothing of this game | Its picture rests on the shared parts |  |
| Speed | **unproven** | Nothing of this game | The board's speed rests on the shared parts |  |

Shared: `naomi-picture` (same), `naomi-cpu` (measured), `naomi-draw-time` (measured), `naomi-sound` (measured).

Known gaps of its own:

- No scene of the game has been held against a board's or a console's.
- No capture of a real board has been held against it.
