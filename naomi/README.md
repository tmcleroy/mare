# MARE's NAOMI and Atomiswave part

For developers. Players: [MARE's README](../README.md) and [the sets each game needs](../docs/SETS.md).

The 36 NAOMI, NAOMI 2 and Atomiswave games, their board and their own front end. It was a project of its own, naomicomp, and the code
still has that name. It builds by itself, with its own `Makefile`, tools and checks; MARE's launcher and packages take its programs.

| Folder | What is in it |
| --- | --- |
| `games/<id>/` | one game: its settings, its features, notes on how its addresses were found, and where its code's blocks are |
| `machine/` | the board: the SH-4's timing, the cartridges and discs, the sound chip, the I/O board |
| `video/` | the graphics chip, on the CPU and on the graphics card |
| `runtime/` | loading a set, and running translated code |
| `port/` | the window, the menu, recordings, online play |
| `tools/` | the translator and the checks |

[Building](docs/BUILDING.md) · [How the toolkit works](docs/TOOLKIT.md) · [Adding a game](docs/ADDING_A_GAME.md) ·
[Accuracy](docs/ACCURACY.md) · [Rewriting routines by hand](docs/READABLE.md) · [Contributing](../CONTRIBUTING.md) ·
[Notices](THIRD_PARTY_NOTICES.md)
