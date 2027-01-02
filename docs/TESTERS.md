# MARE, for testers

MARE plays 78 arcade games (Sega NAOMI, NAOMI 2, Atomiswave, ST-V and Model 2, Sony ZN-1 and ZN-2, Taito G-Net, Namco System 11 and 12)
as native programs. This is an alpha: some things will be wrong, and your reports help fix them.

**There is no game in it.** You need your own copy of each game's ROM set.

There are two packages for each system. The full one has MARE's programs for all the games. The **starter** (`MARE-starter-...`) has the launcher and
no programs: **Install program** on a game gets MARE's program for that one, a few MB. It is not the ROM. Updates bring only what you have installed.
Both start the same way.

## Starting it on a Mac

Apple silicon, macOS 13 or later.

1. Unpack `MARE-macOS.zip` and **move MARE to your Applications folder** before opening it. From Downloads, macOS runs it from a
   read-only place and it can't update itself.
2. Open it. macOS says **"MARE" Not Opened**: Apple could not verify it. MARE isn't signed with Apple's paid certificate. Press **Done**
   (not Move to Trash).
3. Open **System Settings > Privacy & Security**, scroll down to the line about MARE and press **Open Anyway**. Once is enough.

Instead of 2 and 3, one line in Terminal does the same: `xattr -dr com.apple.quarantine /Applications/MARE.app`

## Starting it on Linux, a Steam Deck or a Steam Machine

A 64-bit PC (x86_64) with glibc 2.38 or later: SteamOS as it is now, Ubuntu 24.04, Fedora 39 or newer.

1. On a Steam Deck or Steam Machine, go to Desktop Mode first. Unpack it where it can stay: `tar xzf MARE-linux-x86_64.tar.gz -C ~/Applications` (make the folder first if there is
   none).
2. Start `~/Applications/MARE/mare-launcher`.
3. For Game Mode, add `mare-launcher` to Steam: Games > Add a Non-Steam Game to My Library > Browse. The launcher is all you need to add.

## Starting it on Windows

A 64-bit PC with Windows 10 or later.

1. Right-click `MARE-windows-x64.zip`, **Extract All**, into a folder of your own, not Program Files: MARE updates itself there.
2. Open `mare-launcher` in the `MARE` folder. Windows says **Windows protected your PC**, as MARE isn't signed with a paid certificate.
   Press **More info**, then **Run anyway**.

## Your ROM sets

Press **Look in a folder** on the first page and choose the folder your sets are in. They stay where they are; nothing is copied. It
takes up to a minute for all of them. Dropping a folder or a set on the window works too.

Sets are found by their names, as MAME has them. [SETS.md](SETS.md) lists the name and version for every game, the board's own set some
need beside them, and the games that need a disc or card (`.chd`). When a set can't be used, the game's page says which file is
missing or wrong.

Covers are downloaded by themselves, one after another. To choose another, press **...** on a game's picture.

## Playing

Plug in a controller and play. **Settings > Controls** has the buttons and keys, and **Set up buttons** if the wrong ones respond. **Esc**, F1, or
Start and Select together open the menu in a game. Every game is on free play: just press Start.

An online match needs the same program for that game on both sides: if both have the latest MARE, they match. 0.1.0-alpha.1 plays only with itself.

## If settings or saves are lost

MARE copies your settings, saves, save states and replays before each update, and before a different version first runs. To put them
back: **Settings** (the cog), then **Backups**, for all games or one. What you have now is copied first, so you can go back.

If the launcher won't start: the copies are in `Backups` in MARE's own folder (the table below). Copy what is in the newest good one's
`player` folder over MARE's folder.

## When something goes wrong

1. In the launcher, open **Settings** (the cog), then **Help**, and press **Save** beside **Save a problem report**. It puts one text file in your Downloads folder.
2. [Open an issue on GitHub](https://github.com/tmcleroy/mare/issues) and attach the file with a few words: the game, what you did, what happened, and whether it happens again. A screenshot or a
   short video helps most. For questions there is [Discord](https://discord.gg/cyVJBEgvbE).

The report has MARE's version, your system, which games are set up, why any set was refused, the logs of the last three games you played
and, on a Mac, macOS's own notes of a crash. IP addresses (yours and the other player's), match codes and your user name are taken out
of it; the names players chose online are not. Look through it before you send it. Do it before you play three other games, or the
log you want is no longer in it.

Never send a ROM set, a disc image or a BIOS.

The logs themselves are in MARE's own folder, one for each game in `Games/<game>/logs/game.log`, with your settings and
saves. Send the report, not these: they have the addresses of your online matches in them.

| | |
|---|---|
| Mac | `~/Library/Application Support/MARE` (in Finder: Go > Go to Folder) |
| Linux | `~/.local/share/MARE` |
| Windows | `%APPDATA%\MARE` (type it in Explorer's address bar) |

To start again as new, quit MARE and move that folder away. That takes your saves along with it.

## Known problems

### Games

- **Radiant Silvergun and Final Fight Revenge** can stop on a black picture for a few seconds, about 20 seconds after they start, when
  the computer is busy with something else. They go on by themselves.
- **Flame Gunner** can crash to a black screen at the next Start if a coin goes in during its title animation. The arcade program itself seems to do
  this. **Reset game** in the menu gets out of it.
- **Fighters' Impact** can fill the screen with noise for about four seconds after a coin or Start in its demo, and some colors can be wrong in the
  next fight. **Picture noise fix** on the Game page prevents it. It is on in the Enhanced preset.
- **Power Stone 2** has no first to 3, 5 or 10 online, and in a recording you can't take over the side the computer played. Its training mode has no stage choice.
- **Metal Slug 6** has no hit boxes.
- **Virtua Fighter 4 Final Tuned and Dead or Alive 2 Millennium** have no stage choice or corner reset in training.
- **Guilty Gear XX, Guilty Gear XX Accent Core, Melty Blood Actress Again and Fist of the North Star** have one dummy recording slot instead of three, and no stage choice or corner reset in training.
- **Space Invaders Anniversary** has no hit boxes: the game compares pictures, not boxes.
- **Some screens lose detail** in Flame Gunner, Strider 2 and G-Darius, such as Flame Gunner's title. They are finer than the picture in play, and are
  drawn at that size.

### Online

- **Some players can't connect to each other.** If neither network lets the other in, the match can't start. Try with the other player as host.
- **The Typing of the Dead** has no online play. **Strider 2**, **Crazy Taxi**, **Initial D** and **Psyvariar 2** are for one player.

### Speed

- **The House of the Dead 2** shows one late picture, about a tenth of a second, in each run on a Steam Deck.
- **Virtua Fighter 4 Final Tuned** needs a fast processor. It fell short of full speed on a Windows PC with an i7-7700K.
- **A new scene can stutter once** in the NAOMI games when the graphics card draws them, most of all in Crazy Taxi.
- **Final Fight Revenge and Ehrgeiz** have the least room to spare on a Steam Deck. Higher resolutions, shaders and the input lag options may slow
  them down.
- **Soulcalibur and Tekken 3** on a Steam Deck at 4x: leave Run-ahead and Draw at once off, or nearly every frame is late.

### Close to the arcade, but not the same

- How close each game is to the real board, in picture and in speed, is written down game by game in [ACCURACY.md](ACCURACY.md). In many the
  speed has not been compared with a real board. If you know a game well and something feels fast, slow or out of place, say so.
- **Initial D and Virtua Fighter 4 Final Tuned** are drawn by the graphics card, not exactly as the NAOMI 2 does. Initial D may lack slowdown the
  arcade has.

## Less input lag: what to expect

The options are in the game's menu, under **Game > Input latency**. All are off until you turn them on, and MARE never turns one off for you.

- **They cost speed.** Draw at once and Run-ahead cost the most. If a game stutters, turn them off first. Run-ahead's **Auto** uses only as much as
  the computer can do.
- **Not every game has every option.** Run-ahead and Early frame are in all of them. One frame less is in 69, Draw at once in 58, and Newest
  controls in 32.
- **The gain differs by game.** With One frame less, Draw at once and Newest controls together, Tekken 3 goes from 5 frames to 2. RayStorm goes from
  5 or 6 to 4 or 5.
- **Your screen and controller add their own lag.** The readout doesn't count them. It shows ? until it has had time to measure.
- **In the NAOMI and Atomiswave games**, One frame less, Draw at once and Run-ahead are off while hit boxes are shown.
- **In Virtua Fighter 2**, Draw at once shows the backdrop three frames behind when the camera turns.
- **Early frame** needs VSync off, so the picture can tear.
- **Online**, Newest controls follows the host's setting. The others are your own.
