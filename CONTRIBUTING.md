# Contributing

Thanks for helping! This repository is MARE: the launcher, the arcade boards (`boards/`, and `naomi/` for NAOMI and
Atomiswave) and every game (`games/<id>/`, `naomi/games/<id>/`). A change to a board reaches every game of it at once.

## The rules that keep this project legal

These aren't negotiable; pull requests that break them are closed.

1. **Never add anything from a game.** No ROM, GD-ROM image or part of one, no BIOS, no extracted graphics, sounds or
   text, no EEPROM or settings memory, save states, RAM dumps or video, and nothing generated from a game: generated
   C++ (`work/`), disassembly listings. What a game's folder may hold is its own code, its
   `game.cfg` (the set's file names and checksums, the addresses found), and notes found by playing and watching
   memory; for the NAOMI games also where their code's blocks are (`block_list/`: address, length and part of a hash,
   none of the code). The README's pictures of the games are made by the programs and kept few. The same goes for issues:
   attach logs, not game files.
2. **Never add a key** (each comes from the player's own set when the game loads), and never
   point to where ROM sets, disc images, BIOS files or keys can be found.
3. **Nothing from leaked material**: no leaked source, SDK or documentation, and no names taken from them.
4. **No emulator's code.** Reading an emulator to learn how the hardware behaves is fine, and is credited in
   `THIRD_PARTY_NOTICES.md`; copying its code in is not. (The few BSD-licensed files of MAME's here are listed there.)
5. **Only add code you have the right to contribute**, under the GPL-3.0. Code from other projects must have a
   compatible license and be credited in `THIRD_PARTY_NOTICES.md`.

## Where things go

Everything outside the games' folders may not be about one game: no addresses, names or special cases of a game's.
What a game needs that others do not goes in its `game.cfg` or its own sources (`games/<id>/src`). NAOMI's part has
[notes of its own](naomi/README.md).

A new game also goes in the README: its table of games, and the picture of every title screen (a line in
`tools/titles.txt`, then `tools/make_titles.py`).

`recomp-common/` is a copy of another repository and is never changed here: changes go to
[recomp-common](https://github.com/tmcleroy/recomp-common), then `tools/sync-common.sh`.

## Building and testing

[docs/BUILDING.md](docs/BUILDING.md) has the steps. `make check`, here and in `naomi/`, needs no game: the audit, the copy of
recomp-common, the catalog and the tests.

A change to a translator, a board, the picture, the sound or a game's code needs the games as well, which only someone
with their sets can run:

- `make check-game GAME=<id>`: translated code against the interpreter, save states, rollback, the title and an online match.
- In `naomi/`: `make check GAME=<id>`, `make check-rewrites GAME=<id>` and `make check-online GAME=<id>`.
- With every feature off a game must run exactly as before: the same inputs must give the same frame hashes.

Say in the pull request which were run. Nothing may add input lag or slow a game down: measure when in doubt. Both
the keyboard and gamepads must keep working.

## Code style

- Match the surrounding code: naming, comment density and idiom. Comments explain why.
- C++20; 4-space indents, braces on the same line, lines up to about 120 columns.
- Every source file starts with the license and copyright lines the others have; the audit fails on one without.
- Commit messages: a short summary line, then what changed and why.

## Code of conduct

Be kind and constructive. See [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md).
