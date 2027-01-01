# New versions, and messages to the players

The launcher looks at a repository's GitHub releases as it opens. A newer version is a strip under the top bar with **Update**;
nothing is downloaded before that is pressed, and Play always starts the version that is there. Settings (the cog) has the
version, what the last look found, and **Check now**. A look that fails as MARE opens is said there and nowhere else.
The code is recomp-common's (`launcher/src/update.h`, `messages.h`); this page is what MARE does with it.

## What a release carries

| File | What it is |
|---|---|
| `MARE-macOS.zip`, `MARE-linux-x86_64.tar.gz`, `MARE-windows-x64.zip` | the app, or the folder `MARE/`: what a player downloads the first time |
| `MARE-starter-macOS.zip`, `MARE-starter-linux-x86_64.tar.gz`, `MARE-starter-windows-x64.zip` | the same with no game's program in it (`tools/release/starter.sh`) |
| `update-macos.txt`, `update-linux-x86_64.txt`, `update-windows-x64.txt` | every file in it, with its SHA-256 and where in the archive its bytes are |
| `update-macos-starter.txt` | the same for the Mac's starter, whose signature is another |

An update reads the list, compares it with the files here, and downloads **only the bytes of those that differ**, as ranges
of the archive. Each file is checked against its SHA-256 before any is put in place; if one is not right, or can't be put
in place, all stays as it was. Files not in the list are the player's and are left alone: on Linux `rom/` is in the folder.
Settings, saves, replays and covers are in the player's own folder, which an update never opens.

So that a game nobody touched is the same file in the next version, **programs don't have the version compiled in**: they read
`version.txt` (`frontend/app_version.h`). `tools/release/macos.sh` names each program that breaks this.

## One game's program

A game whose program isn't here has **Install program** in place of Play, and under it "MARE's program for this game, 8 MB. ROM not included."
It is never a bare "Download", and errors say "program" too: nobody may take it for a ROM. `launcher/src/program_install.h` does it:

- It comes out of the **release of the launcher's own version**, as a range of the full archive, so a launcher and a program always match. An older
  launcher installs its own version's programs; the update brings both forward. **So keep every release's files online**: a deleted release's launcher
  can install nothing until it is updated. A build whose version has no release says that there is no program to install.
- It is downloaded in pieces, checked against the list's SHA-256, and put in place whole. Canceled or cut off, the pieces stay in `Programs/parts-<version>`
  in the player's folder and the next try goes on from there. A damaged one is deleted. A server that doesn't do ranges is stopped at the first piece.
- **Linux and Windows**: it goes beside the launcher, as the full package has it.
- **Mac**: it goes in `Programs/` in the player's folder, outside the app. The signature lists every file of `MARE.app`: one added or taken away in
  `Contents/MacOS` makes it "a sealed resource is missing or invalid", and macOS runs no program from the places a signature lets change
  (`Resources/*.lproj`). The launcher tells such a program where the app is (`MARE_APP_BASE`), for the shaders and `version.txt` (`port::AppBase`).
- **Remove program…**, in a game's menu, deletes that one file. Saves, settings and the ROM set stay. In a Mac's full app there is none, for the
  same signature: the programs in it come and go together.

An update looks only at what is here:

- A game of this version that isn't installed is neither counted nor downloaded. A game new in the release comes only to a player who has all the others.
- A Mac app with no game in it follows `update-macos-starter.txt`; its programs in `Programs/` are counted with it, downloaded and checked before the app
  is replaced, and put in place as the new launcher starts.
- When no file here differs, nothing is said. The launcher has its version compiled in, so in practice **each release has at least the launcher to
  offer**, a few MB. It is offered, never forced: Play starts what is installed.
- A starter unpacked by hand over an older one leaves the older version's programs as they are until the next update, or until they are removed and
  installed again.

## Making one

Start with `tools/release/release.sh` for a dry run. [Making a MARE release](RELEASING.md) covers the machines,
the builds, checking updates, resuming a stopped job and the separate draft upload.

- The release's tag is `v` and the version. A version with a `-` (`0.1.0-alpha.2`) is offered only to versions that have one
  too, and is made a pre-release on GitHub. In order: `alpha.1`, `alpha.2`, `beta.1`, `dev`, then `0.1.0`: a `0.1.0-dev` build is
  told of no alpha.
- Both copies of an online match need the same program for that game, from whichever release ([ONLINE.md](ONLINE.md#which-copies-can-play-each-other)). A NAOMI
  match kept as a replay plays only in the version that kept it.
- A list of files the launcher can't read shows as nothing at the top and as a failed look in Settings. The scripts write it; never
  by hand.

## The player's settings and saves

`frontend/player_backup.h` copies them to `Backups/` in the player's folder before a new build touches them: just before the updater
puts it in place, and at the first start of any build that isn't the last one that ran (put there by hand, by Steam, or an older one
gone back to), before the launcher or a game reads or moves a file. Its head says what is copied, how, and how many are kept.

- A build is told by `build.txt` beside `version.txt`: the commit (`tools/release/build_id.sh`). A package without it is refused by
  `tools/release/rehearse.sh`.
- With no backup possible (a full disk, a folder that can't be written to) the launcher says so and `folders.h` moves nothing.
- **If MARE won't start**: quit it, and copy what is in a backup's `player` folder over MARE's own folder (macOS
  `~/Library/Application Support/MARE`, Windows `%APPDATA%\MARE`, Linux `~/.local/share/MARE`). The backups are in its `Backups`.
- A restore is asked for in Settings > Backups and done as the launcher starts again, before it reads anything.
- Left out: covers, shaders, logs, videos, pictures, soundtracks' audio, ROM sets. Everything else is copied, a kind of file nobody
  thought of too. **A new folder that can be made again belongs in `LeftOutFolder`.**
- Tests: `make check-backups`; with a real launcher, `tools/release/try_backup.sh APP WORK`.

## Import from the apps of before

Settings > Backups > Import (`launcher/src/player_import.h`) copies a player's things from CPS-2 Recomp, SF3comp, Neogecomp or
Spelunkomp, for the games MARE has. Like a restore, it is done as the launcher starts again, with a backup made first.

- The apps' folders are found beside MARE's own; a portable copy's with Choose. They are only read.
- **A game is matched by its id (`launcher.ini`) and its folder's name (`Games/<name>`). A game brought into MARE keeps both**, or its
  players' things are not found.
- A file or a launcher choice MARE has stays. A game not played in MARE yet (no `saves`, no `logs`) takes the app's settings.
- Not copied: logs, downloaded covers, ROM sets (only where they are), the library's sorting and layout, the online room's secret.
- It can be done again once MARE has more of an app's games. A new app goes in `kApps`.
- Tests: `make check-import`; with a real launcher, `tools/release/try_import.sh LAUNCHER WORK [FROM]`.

## Messages

`tools/message.py` in recomp-common writes them, for every port at once; MARE's name in a message's `for` is `mare`, whatever
repository its releases are in. Only versions built with `UPDATE_REPO` show them.
It defaults to `tmcleroy/mare` unless another repository is given at build time.

## Trying it without a release

`make check-programs` installs and updates programs from made-up releases, with a server that misbehaves. `tools/release/try_programs.sh APP WORK`
does it with a real launcher and programs.

`RECOMP_UPDATE_RELEASES` and `RECOMP_MESSAGES` name other files, `file://` ones too. `tools/release/try_update.sh OLD.app NEW.app`
makes a release of NEW in a folder, updates a copy of OLD from it and checks what is left (two MARE folders on Linux, and on Windows from WSL). `tools/release/rehearse.sh` does that and the rest of a release's
checks from two packages: what is in them, a first start from nothing, sets that can't be used, games starting, the launcher opening again.
