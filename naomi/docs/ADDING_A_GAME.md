# Adding a game

How to add a NAOMI or Atomiswave game to MARE. Written to be followed step by step, by a person or an agent.
The best guides are the games already here: `git log --stat -- games/<id>` shows each game's commits in order. Read the
first ones of the game nearest yours before you start:

- `games/mvsc2`: a plain NAOMI cartridge (the M1 board), no disc.
- `games/cvs2`, `games/ggxx`, `games/ikaruga`: GD-ROM games (the DIMM board).
- `games/pstone2`, `games/zombrvn`, `games/crzytaxi`: cartridges of the M2 board.
- `games/mbaa`, `games/ausfache`: the M4 board. `games/hotd2`: a cartridge with no NAOMI header, with light guns.
- `games/dolphin`, `games/fotns`, `games/mslug6`, `games/kofxi`, `games/kofnw`, `games/ggisuka`, `games/ngbc`, `games/rumblef`, `games/samsptk`: Atomiswave.
- `games/cvs2mf`: another version of a game (`version_of`, a split set).

Read [CONTRIBUTING.md](../../CONTRIBUTING.md) first. Its rules hold here without exception: nothing from a game goes into
the repository (no ROM, disc, BIOS or key, no extracted graphics, sound or text, no save states or dumps, no generated
code, no disassembly), no emulator's code, and no game's addresses outside `games/<id>/`. Never write where sets, discs
or BIOS files can be found.

There is no game to add without your own copy of its ROM set (and, for a GD-ROM game, its disc image). The NAOMI and
Atomiswave BIOS are not needed: the board starts in C++.

## What a game is here

A game is a folder, `games/<id>/`:

| File | What it is |
| --- | --- |
| `game.cfg` | Its settings: names, the ROM set's files and checksums, the board, the addresses found. Read by the program, the launcher and the checks. |
| `game.toml` | Its catalog entry: what a player browsing many games filters by. |
| `block_list/` | The blocks of its SH-4 code that are translated: address, length and a hash of each, no code. Made by `tools/translate.sh`. |
| `src/game.cpp` | Its features: `ThisGame()` gives a `Game` (`runtime/game.h`). Its RAM addresses live here and in a header beside it. |
| `PROGRESS.md` | Notes on how each address and fact was found, and what is left. |

Every `games/*/game.cfg` is found by CMake, so a new folder is built and shown in the launcher without any list to
edit. The toolkit (everything outside `games/`) may not be about one game: what a game needs that others do not goes in
its `game.cfg` or its own sources.

## 1. The id and the set

- The id is MAME's name for the set (`mvsc2`, `cvs2`, `dolphin`), lowercase. A folder named so is the id forever.
- You need your own set in a folder (`../naomi-roms` is the scripts' default, `ROMS` below): `<set>.zip` or
  `<set>.7z`, and for a GD-ROM game the disc image `<set>/<file>.chd` beside it (as `../docs/SETS.md` says). Never
  commit them.
- A set that shares files with another (a split set) names it in `rom_parent` (`games/cvs2mf` names `cvs2`); its
  shared files are looked for in the sets `rom_parent` names, beside it.
- Another version of a game has its own folder and `version_of = <id>` in its `game.cfg` (and in its `game.toml`).

## 2. game.cfg: the names

Copy the nearest game's `game.cfg` and change:

```
name = Dolphin Blue
title = Dolphin Blue
id = dolphin
released = 2003
app_id = io.github.tmcleroy.dolphinrecomp
disclaimer = Not affiliated with Sammy or Sega.
buttons = Shot|Jump|Special
```

- `name` is the short name, `title` the full one, `released` as `YYYY` or `YYYY-MM`.
- `buttons`: the game's buttons as it calls them, in the order of the launcher's Controllers page. `pad_buttons` says which pad button each is on (`games/dolphin`: `x|a|b`).
- `series` (optional) and `version_of` are as `game.toml`'s: the catalog check wants them to agree.
- Every file starts with the license lines the others have (`tools/audit.sh` fails on one without).

## 3. game.cfg: the set and the board

Cartridge games (NAOMI):

- `rom_set`, `rom_name` (the set as the player sees it), `board` (`m1`, `m2` or `m4`: the cartridge's board; leave it
  out for a plain one), `rom_size`, and `rom = file:crc@offset ...`, each file where it loads in the cartridge's space.
  `rom_interleave` and `rom_copy` (`games/mvsc2`) are for files laid out in turn or copied. `m1_streams` (M1),
  `m2_samples` (M2) and `m4_id` and `pic` (M4) are the board's own facts: copy them from the nearest game and find
  yours (the keys are worked out from the player's own files when the game starts, never stored).
- A cartridge with no NAOMI header (`games/hotd2`) says what its boot copies: `boot_program = cart offset:RAM address:length`.

GD-ROM games (`board = dimm`):

- `rom_set`, `rom_name`, `gdrom = <set>/<file>.chd`, `gdrom_sha1`, and `pic = <file>:crc`: the DIMM board's security PIC
  from the zip. The game's key is worked out from it at load, never stored.
- `region = japan` where the disc is a Japanese one (`games/cvs2mf`).

Atomiswave games:

- `system = atomiswave`, with `rom_set`, `rom_name`, `rom_size` and `rom` as a cartridge's. There is no `board`.
  The Atomiswave BIOS is not needed either.

Other board facts, each used by the games that need it: `naomi2 = yes` and `card_reader = sanwa` (`games/initdexp`),
`light_guns = 2` (`games/hotd2`, `games/lupinsho`), `maple_keyboards` (`games/totd`), `rotate = 270` (a game shown upright,
`games/ikaruga`), `pad_rewind` (`games/crzytaxi`) and `soundtrack = yes` (a custom soundtrack, `games/ikaruga`).

`tools/romdat.py` writes `dat/naomicomp.dat`, the list of every set and file for a ROM manager, from the games'
`game.cfg`. Run it after adding the set (`tools/romdat.py --roms <folder of your sets>`), and commit the result; CI runs
`tools/romdat.py --check`.

## 4. Boot it

```sh
make GAME=<id>                    # build/<id>/<id> and its headless runner build/<id>/naomi-headless
build/<id>/naomi-headless --game games/<id>/game.cfg --roms ROMS --frames 3000
```

With no translated code a game runs in the SH-4 interpreter, slowly, which is enough to see it start. A game that
does not boot is a fact of the board missing from the toolkit: add it to the toolkit for every game (no game's names or
addresses there) and say so in the pull request. [docs/BIOS.md](BIOS.md) and [docs/FILES.md](FILES.md) say how the
board starts and how a game reads its files.

Find where the game takes its coins and Start (`--coin FRAME` and `--press FRAME:COUNT:BITS` on the headless
runner, `docs/BUILDING.md`'s checks use the same). Write down the frame of each: the checks and `tools/explore.sh` need
them.

## 5. Translate its code

`tools/translate.sh` runs the game a block at a time, records the blocks it runs and makes C++ of them into
`work/<id>/gen` (ignored by Git), then builds with it. The list of blocks, `games/<id>/block_list/`, is committed;
the code is not, and is read from the player's set each time.

```sh
GAME=<id> tools/translate.sh ROMS 3000 --coin 1700 --press 1900:8:8000   # the run's options reach play
GAME=<id> tools/explore.sh ROMS                                          # more paths: arcade, versus, training
GAME=<id> tools/translate.sh ROMS 0                                      # translate what explore found
GAME=<id> tools/check.sh ROMS
```

- `tools/explore.sh` has a recipe for each game, a `case` on `$GAME` at its top: the coin and Start frames, the
  `RECIPE` that reaches play, and the kinds of run (a fighting game's `training`, `arcade` and `versus`; a shooter's
  kinds are fewer: see `dolphin` or `ikaruga`). It says "no recipe" for a game it does not know. Add yours by copying
  the nearest.
- Repeat `explore` and `translate.sh ROMS 0` until a held-out run (a seed explore did not use) leaves almost no block
  to the interpreter. `explore.sh` prints each run's interpreted share.
- `tools/check.sh ROMS` is the gate: the interpreter and the translated code must leave the same RAM, registers and
  cycle count after every frame. Run it over the recipe that reaches play (`GAME=<id> tools/check.sh ROMS 3400 --coin
  ... --press ...`). `make check GAME=<id>` does it with the build.

## 6. The game's features: src/game.cpp

`games/<id>/src/game.cpp` defines `ThisGame()`, which returns a `Game` (`runtime/game.h`): its `features` (each a
setting in the launcher and the in-game menu), `beforeFrame` and `afterFrame` hooks that act on the board's RAM,
`session` (a fighting game's facts for its training sessions, `runtime/session.h`), `rewrites`, `songs` for a custom
soundtrack, and the hooks for match replays and online sets. Start from `games/dolphin/src/game.cpp` (the smallest) and
`games/pstone2/src/game.cpp`; the addresses go in a header beside it, with how each was found (a dump, a run).

- **Free play** first: a coin through the board's coin switch whenever the credits run low, so the game counts it as its
  own. It gives every later test a game that starts by itself.
- Then what the genre has. A fighting game gives its facts so the Training page and match replays work, as `games/mvsc2`
  and `games/cvs2` do; read [docs/TRAINING.md](TRAINING.md), which also says what the other games' training pages
  hold. A game of a genre not here yet starts with free play and what the nearest game has.
- A fighting game also gives `Game::person`: it hands a side the computer plays to a person, so a one-player replay can be
  taken over as player 2. It takes more than the byte that says who plays the side: the side's controls must be read too.
  Record a match against the computer and one of two players (`--match-record`, `--random SEED:FROM:1` and `:3`), run both
  with `--match-replay FILE --match-seek-test`, and compare the memory where they differ. What was missing so far: a "player
  is in" mark the game makes again every frame from a second copy (KOF XI, NeoGeo Battle Coliseum, Project Justice), or the
  fighter's pointer to its pad (Akatsuki Blitzkampf, Senko no Ronde). A few hundred bytes that "go by its controls" are
  only the controls being read; thousands mean that the side answers.
- A feature changes nothing with it off: the same inputs must give the same frame hashes as before it was added
  (`naomi-headless --frame-hash`). Gameplay changes are an option, off in the default (Pure) settings.
- Writing a routine again as readable C++ is [docs/READABLE.md](READABLE.md), checked by `tools/check_rewrites.sh`.

### The model viewer's facts (a 2D fighting game)

The 2D fighting games here have a model viewer, all but The King of Fighters Neowave (Alternative modes, Model viewer): one character alone, on a stage or a
plain colour, at any size, going through any of its animations. `runtime/model.h` does all that is the same; the game
says the rest in a `model::Description` (`games/sfz3u/src/model.cpp` is the one to copy), and `Game::model` points at it.
It is reached through the game's training session, so that comes first.

- `characters`, `stages`, `choose`: who is there, and the bytes that make the match with them, held from the first choice
  screen until the round. Every one the game has, its hidden ones too.
- `ready`: the round is under way and stays so. The viewer ends when it says no, so nothing in the round may end it: `keep`
  holds the clock and the health.
- `begin` and `keep`: the character in the middle; the second player off the picture, not followed by the camera, and
  touching nothing.
- The animations: `NAOMICOMP_WATCH=lo-hi` on the record's field that changes as the character stands names the routine
  that steps its animation; the routines that begin one show where a character's lists are; both say what a frame is
  (its time, its end, what comes next). `showFrame` puts one in the record and keeps the game's own stepping off it. Lists
  of animation numbers do as well as addresses: what a "frame" is is the game's own business, but not 0.
- `part`: what each polygon of the picture is, from its texture's place, palette and format, its depth and its place in the
  lists: `NAOMICOMP_SCENE_DUMP=FILE:RENDER` in a fight, then `NAOMICOMP_MODEL_POLYS=FILE:RENDER` in the viewer. The panel, the
  second player and its shadow are `Hidden`. `look` runs before each picture, for a rule that needs the game's RAM.
- `anchor` and `behind`: the character's feet in 640 x 480 by the RAM, and how many frames later the picture shows them:
  at a size of 4x while walking and jumping the character stays where it is.

`tools/check_model_viewer.sh <id> ROMS HEADLESS` runs every character through every animation, and saves one. Then look:
pictures (`naomi-headless --viewer --features model_character=N,model_background=N,model_size=N,model_animation=N --shot
FRAME:FILE`) of several characters on several stages, large and small, on a plain colour, in animations of every list, and
a saved picture.

## 7. The picture, widescreen and side art

The picture comes from what the game's graphics library hands the board ([docs/VIDEO.md](VIDEO.md)).

- `video_source = board` takes the frame where the library's work reaches the board, for a game whose library is not
  Kamui2's Capcom build or whose routines are not found (`games/ggxx`, `games/dolphin` and most of the others use it).
  A game with Kamui2's routines gives them instead (`video_register_write`, `video_copy`, `video_clear`,
  `video_dma_queue`, `video_render_wait`, `video_event_poll`, each `address:bytes:CRC-32`; `games/mvsc2`) and, for
  the files it reads, `files_dma`, `files_pio` (and `files_dma_m1`, `files_table` on the M1 board; docs/FILES.md). A
  routine whose CRC does not match is not used.
- Level 2 (the library's calls: `video_sprite_put`, `video_quad_put`, `video_model_draw`, `video_texture_load`,
  `video_slot_load`, `video_slot_palette`) is recorded for the features that need it, widescreen among them.
- **Widescreen** is the `video_wide_*` keys. Every game has `video_wide_scene = address:value` (the byte that says a
  fight or a stage is on: the picture is wide then, other screens are shown in the middle). The rest depends on the
  game: the HUD's layers (`video_wide_hud_layers`) or depth (`video_wide_hud_depth`, `video_wide_piece_depth`), what
  stays whole in the middle (`video_wide_centre`), screens stretched across (`video_wide_screen_layers`,
  `video_wide_screen_depth`), `video_wide_bands`, `video_wide_hud_inside`. The meaning of each, with how a game's
  values were found, is in docs/VIDEO.md ("Widescreen", "The 3D games"). `Game::wideDescription` words the switch for a
  game that is not a fighting game.
- Check it: `naomi-headless ... --frame-hash` over a recipe is the same with widescreen on and off; look at the stages by eye in a window. Say in `PROGRESS.md` what was seen and what was not.
- **Side art**: `side_art_1 = Title | FRAME | x y width height` names the frame of the game's title screen and the part
  of the 640 x 480 picture kept (leave out the credit line). The game's program makes it with `--make-side-art-here`,
  and the launcher shows it as the game's title picture. `side_art_press` (`games/ikaruga`) gives presses on the way, for a game that waits for Start. Up to `side_art_8` more moments can be named.
- **Cover**: `cover = <name>` is a libretro thumbnail's file name (Sega_-_Naomi's Named_Boxarts), or a whole address, with
  `||` between several; the first shows until the player chooses another.

## 8. The launcher, the app and the catalog entry

The launcher (recomp-common's, with `LAUNCHER_COLLECTION`) is built once for every game: `make launcher`. A game with
a `game.cfg` is in it: the Library, its Controllers page and its settings come from `game.cfg` and `Game::features`.

- `make games` builds every game's program (`build/<id>/<id>`); `make collection` (`tools/collection.sh`) builds them
  with the launcher; `make app` (`tools/make_app.sh --collection`) is the macOS app of them. A game with no
  `work/<id>/gen` is built without translated code and runs interpreted. Try the new game through the launcher with
  your sets in its ROM folder.
- `games/<id>/game.toml` is the catalog entry, by `recomp-common/launcher/catalog/README.md`: schema 1, `id`, `title`,
  `series`, `released`, `developer`, `board` (`naomi`, `naomi-gd` or `atomiswave`), `genre`, `subgenre`, `players`,
  `orientation`, `controls`, `status` and `features`. Words in the fixed lists are keys of
  `recomp-common/launcher/catalog/vocab.toml`; add a word there before using it (in the recomp-common repository, then
  `tools/sync-common.sh`: `recomp-common/` is never changed here). `features` lists what the port adds, from the
  `[feature]` list: `online`, `rollback`, `training`, `widescreen`, `soundtrack`, `side-art`, `replays`, `modes`,
  `hit-boxes`, `colour-editor`, `model-viewer`, `stages`, `guest-stages`, `crt`, `save-states`. List only what the
  game has. `title`, `released`, `series` and `version_of` must agree with `game.cfg`.

```sh
python3 recomp-common/launcher/catalog/check_manifest.py --require .
```

checks every entry against `vocab.toml` and its `game.cfg`, and that every game has one (Python 3.11 or later; CI
runs it).

## 9. The checks

`make check` (no `GAME`) runs the ones that need no game: `tools/audit.sh` (nothing from a game, no keys, no personal
paths, the license lines), `tools/sync-common.sh --check` and the self-tests. Then, with your own sets:

- `make check GAME=<id>` (`tools/check.sh ROMS`): the interpreter and the translated code leave the same state after
  every frame, with no block left to the interpreter.
- `make check-rewrites GAME=<id>` (`tools/check_rewrites.sh ROMS`), if the game has rewrites.
- `naomi-headless ... --frame-hash`: with every feature off, the same inputs give the same frame hashes as before your
  change, on macOS and Linux alike.
- `make check-online GAME=<id>` (`tools/check_online.sh`): two copies play each other and their hashes agree, where the
  game has online play.
- `tools/romdat.py --check`, and the catalog check above.

`make` takes `ROMS=<folder>` (`../naomi-roms` unless named). Say in the pull request which checks were run. Nothing may
add input lag or slow a game down: measure when in doubt. A keyboard and gamepads must both work.

## 10. The words

- MARE's `README.md`: the game in its table; `tools/set_list.py` writes its row in `docs/SETS.md`.
- `docs/BUILDING.md` (the sets the build needs and the list of ids) and `docs/TRAINING.md` where the game has a Training page.
- MARE's `CHANGELOG.md`: a line.
- `games/<id>/PROGRESS.md`: the set and its source, how each address was found, the checks that passed and how long
  they ran, and what was not seen.
- Pictures of the game in the README are made by the program and kept few (`CONTRIBUTING.md`); none from a game's files.

Then `tools/audit.sh`.
