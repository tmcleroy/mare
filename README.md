<p align="center"><img src="assets/icon/logo.svg" alt="MARE" width="360"></p>

# MARE: Multiple Arcade REcomp

**[Join me on Discord](https://discord.gg/cyVJBEgvbE)**

[![Release](https://img.shields.io/github/v/release/tmcleroy/mare?include_prereleases)](https://github.com/tmcleroy/mare/releases)
[![License: GPL-3.0](https://img.shields.io/badge/license-GPL--3.0-blue)](LICENSE)

**Unofficial native ports of 81 arcade games for macOS, Windows and Linux (Steam Deck and Steam Machine included), in one download with one launcher.**
The games are from Sega NAOMI, NAOMI 2, Atomiswave, ST-V and Model 2, Sony ZN-1 and ZN-2, Taito G-Net, Namco System 11 and 12, and a Kaneko Z80 board. Each game's code is
translated to C++ ahead of time.



https://github.com/user-attachments/assets/75391af7-2e33-4e59-88df-8c1f702f409a



- **Online play with rollback netcode** in the 75 two-player games, with a lobby and spectators.
- **Training mode** in every fighting game: hit boxes, frame data, a frame meter, and a dummy that records and replays.
- **Practice options** in the shooters, such as stage select and infinite lives. All but one have hit boxes.
- **Save states, rewind and free play** in every game.
- **Recordings** of your latest plays. Watch them, or take over at any point.
- **Higher resolution** (2x to 4x) in all but the ST-V games and Heavy Unit.
- **Widescreen** in 26 NAOMI and Atomiswave games.
- **CRT shaders**.
- **Arcade monitor and CRT TV output**, with a 240p launcher made for it.
- **Custom soundtracks** in 15 games.
- **Input lag options**, off by default.
- **Big Picture mode** for playing with a gamepad.

**[Get started](#getting-started)** · **[The games](#the-games)**

**No game files are included.** You need your own ROM sets. [docs/SETS.md](docs/SETS.md) lists the set for each game. This project cannot help you get them.

> **Alpha.** There will be bugs. [Known problems and how to report one](docs/TESTERS.md).

| | |
|---|---|
| ![Games in the launcher](docs/screenshots/launcher-my-games.jpg) | ![Big Picture](docs/screenshots/launcher-big-picture.jpg) |
| ![Marvel vs. Capcom 2](docs/screenshots/mvsc2.jpg) | ![Capcom vs. SNK 2](docs/screenshots/cvs2.jpg) |
| ![Virtua Fighter 4](docs/screenshots/vf4.jpg) | ![Guilty Gear XX](docs/screenshots/ggxx.jpg) |

## The games

![The title screens of the games](docs/screenshots/titles.jpg)

| System | Games |
|---|---|
| **Sega NAOMI** (24) | Akatsuki Blitzkampf, Border Down, Cannon Spike, Capcom vs. SNK 2, Capcom vs. SNK 2 (Japan), Crazy Taxi, Dead or Alive 2 Millennium, Guilty Gear XX, Guilty Gear XX Accent Core, Ikaruga, Lupin the Third: The Shooting, Marvel vs. Capcom 2, Melty Blood Actress Again, Power Stone 2, Project Justice, Psyvariar 2, Senko no Ronde, Street Fighter Zero 3 Upper, The House of the Dead 2, The Typing of the Dead, Trizeal, Under Defeat, Virtua Tennis 2, Zombie Revenge |
| **Sega NAOMI 2** (2) | Initial D, Virtua Fighter 4 Final Tuned |
| **Atomiswave** (10) | Dolphin Blue, Fist of the North Star, Guilty Gear Isuka, Metal Slug 6, NeoGeo Battle Coliseum, Samurai Shodown VI, The King of Fighters Neowave, The King of Fighters XI, The Rumble Fish, The Rumble Fish 2 |
| **Sega ST-V** (9) | Cotton 2, Cotton Boomerang, Final Fight Revenge, Groove on Fight, Guardian Force, Puyo Puyo Sun, Radiant Silvergun, Shienryu, Soukyugurentai |
| **Sega Model 2** (1) | Virtua Fighter 2 |
| **Sony ZN-1** (12) | Bloody Roar, Bloody Roar 2, Brave Blade, Dead or Alive ++, Fighters' Impact, Flame Gunner, G-Darius, Psychic Force, RayStorm, Sonic Wings Limited, Star Gladiator, Street Fighter EX Plus |
| **Sony ZN-2** (6) | Plasma Sword, Rival Schools, Street Fighter EX2 Plus, Strider 2, Tech Romancer, Tetris: The Grand Master |
| **Taito G-Net** (8) | Chaos Heat, Night Raid, Psyvariar: Medium Unit, Psyvariar: Revision, RayCrisis, Shikigami no Shiro, Space Invaders Anniversary, XII Stag |
| **Namco System 11** (3) | Soul Edge, Tekken, Tekken 2 |
| **Namco System 12** (5) | Ehrgeiz, Fighting Layer, Soulcalibur, Tekken 3, Tekken Tag Tournament |
| **Kaneko Z80** (1) | Heavy Unit |

The launcher says 80 because both versions of Capcom vs. SNK 2 are on one page.

## Getting started

| System | You need |
|---|---|
| macOS | Apple silicon, macOS 13 or later |
| Windows | 64-bit, Windows 10 or later |
| Linux | 64-bit PC, glibc 2.38 or later |

1. Download MARE from [Releases](https://github.com/tmcleroy/mare/releases) and unpack it. On a Mac, move it to Applications. The full package has
   the programs for all 81 games. The small **starter** has none: press **Install program** on the games you want. Neither has ROMs.
2. Open it. MARE isn't signed, so macOS and Windows show a warning the first time: [how to open it](docs/TESTERS.md#starting-it-on-a-mac).
3. Press **Look in a folder** and choose your ROM folder.
4. Press **Play** on a game.

## Accuracy

Games run at the arcade's speed, slowdown included, by default. Many haven't been compared with a real board yet. [docs/ACCURACY.md](docs/ACCURACY.md) has
the details for each game.

Any code that wasn't translated runs in an interpreter. In the games measured so far, that is close to none.

## Building

[docs/BUILDING.md](docs/BUILDING.md) explains how to build MARE with your own ROM sets.

## My other arcade ports

- [CPS-2 Recomp](https://github.com/tmcleroy/cps2recomp)
- [SF3comp](https://github.com/tmcleroy/sf3comp)
- [Neogecomp](https://github.com/tmcleroy/neogecomp)
- [Spelunkomp](https://github.com/tmcleroy/spelunkomp)

## License

[GPL-3.0](LICENSE). Third-party code is listed in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) and
[naomi/THIRD_PARTY_NOTICES.md](naomi/THIRD_PARTY_NOTICES.md).

MARE is not affiliated with or endorsed by the companies that made these games or systems.
