# New versions, and messages to the players

The launcher looks at a repository's GitHub releases as it opens. A newer version is a strip under the top bar with **Update**;
nothing is downloaded before that is pressed, and Play always starts the version that is there. Settings (the cog) has the
version, what the last look found, and **Check now**. A look that fails as MARE opens is said there and nowhere else.
The code is recomp-common's (`launcher/src/update.h`, `messages.h`); this page is what MARE does with it.

## What a release carries

| File | What it is |
|---|---|
| `MARE-macOS.zip`, `MARE-linux-x86_64.tar.gz`, `MARE-windows-x64.zip` | the app, or the folder `MARE/`: what a player downloads the first time |
| `update-macos.txt`, `update-linux-x86_64.txt`, `update-windows-x64.txt` | every file in it, with its SHA-256 and where in the archive its bytes are |

An update reads the list, compares it with the files here, and downloads **only the bytes of those that differ**, as ranges
of the archive. Each file is checked against its SHA-256 before any is put in place; if one is not right, or can't be put
in place, all stays as it was. Files not in the list are the player's and are left alone: on Linux `rom/` is in the folder.
Settings, saves, replays and covers are in the player's own folder, which an update never opens.

So that a game nobody touched is the same file in the next version, **programs don't have the version compiled in**: they read
`version.txt` (`frontend/app_version.h`). `tools/release/macos.sh` names each program that breaks this.

## Making one

Start with `tools/release/release.sh` for a dry run. [Making a MARE release](RELEASING.md) covers the machines,
the builds, checking updates, resuming a stopped job and the separate draft upload.

- The release's tag is `v` and the version. A version with a `-` (`0.1.0-alpha.2`) is offered only to versions that have one
  too, and is made a pre-release on GitHub. In order: `alpha.1`, `alpha.2`, `beta.1`, `dev`, then `0.1.0`: a `0.1.0-dev` build is
  told of no alpha.
- Both copies of an online match need the same version, and a NAOMI match kept as a replay plays only in the version that kept it.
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

## Messages

`tools/message.py` in recomp-common writes them, for every port at once; MARE's name in a message's `for` is `mare`, whatever
repository its releases are in. Only versions built with `UPDATE_REPO` show them.
It defaults to `tmcleroy/mare` unless another repository is given at build time.

## Trying it without a release

`RECOMP_UPDATE_RELEASES` and `RECOMP_MESSAGES` name other files, `file://` ones too. `tools/release/try_update.sh OLD.app NEW.app`
makes a release of NEW in a folder, updates a copy of OLD from it and checks what is left (two MARE folders on Linux, and on Windows from WSL). `tools/release/rehearse.sh` does that and the rest of a release's
checks from two packages: what is in them, a first start from nothing, sets that can't be used, games starting, the launcher opening again.
