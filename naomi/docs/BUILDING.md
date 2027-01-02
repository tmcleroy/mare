# Building

You need your own sets (each a `.zip` or a `.7z`) in one folder (`ROMS` below): `mvsc2.zip` for Marvel vs. Capcom 2; `cvs2.zip` and the GD-ROM
image `cvs2/gdl-0008.chd` for Capcom vs. SNK 2; `ggxx.zip` and `ggxx/gdl-0011.chd` for Guilty Gear XX; `ggxxac.zip` and `ggxxac/gdl-0041.chd` for Guilty Gear XX Accent Core (Japan); `mbaa.zip` for Melty Blood Actress Again; `ikaruga.zip` and `ikaruga/gdl-0010.chd` for Ikaruga (Japan); `bdrdown.zip` and `bdrdown/gdl-0023a.chd` for Border Down; `psyvar2.zip` and `psyvar2/gdl-0024.chd` for Psyvariar 2 (Japan); `trizeal.zip` and `trizeal/gdl-0026.chd` for Trizeal (Japan); `senko.zip` and `senko/gdl-0030a.chd` for Senko no Ronde (Japan); `undefeat.zip` and `undefeat/gdl-0035.chd` for Under Defeat (Japan); `sfz3ugd.zip` and `sfz3ugd/gdl-0002.chd` for Street Fighter Zero 3 Upper (Japan); `pjustic.zip` for Project Justice; `pstone2.zip` for Power Stone 2; `cspike.zip` for Cannon Spike; `doa2m.zip` for Dead or Alive 2 Millennium; `crzytaxi.zip` for Crazy Taxi; `zombrvn.zip` for Zombie Revenge; `vtennis2.zip` and `vtennis2/gds-0015a.chd` for Virtua Tennis 2; `fotns.zip` for Fist of the North Star
(Atomiswave); `dolphin.zip` for Dolphin Blue (Atomiswave); `mslug6.zip` for Metal Slug 6 (Atomiswave); `kofxi.zip` for The King of Fighters XI (Atomiswave); `ggisuka.zip` for Guilty Gear Isuka (Atomiswave); `ausfache.zip` for Akatsuki Blitzkampf Ausf. Achse; `kofnw.zip` for The King of Fighters Neowave (Atomiswave); `ngbc.zip` for NeoGeo Battle Coliseum (Atomiswave); `rumblef.zip` for The Rumble Fish (Atomiswave); `rumblef2.zip` for The Rumble Fish 2 (Atomiswave); `samsptk.zip` for Samurai Shodown VI (Atomiswave); `totd.zip` for The Typing of the Dead; `hotd2.zip` for The House of the Dead 2; `lupinsho.zip` and `lupinsho/gds-0018a.chd` for Lupin the Third: The Shooting; `vf4tuned.zip` and `vf4tuned/gds-0036f.chd` for Virtua Fighter 4 Final Tuned. No NAOMI or Atomiswave BIOS is needed. Nothing from them is ever committed: the
translated code goes to `work/<id>/` and builds to `build/`, both ignored by Git.

Tools: CMake 3.24+, Ninja, a C++20 compiler (Apple clang or GCC 13+), Python 3, zlib and liblzma, and SDL 3 (macOS:
`brew install cmake ninja sdl3 xz`).

## macOS

```sh
cmake -S . -B build/mvsc2 -G Ninja -DCMAKE_BUILD_TYPE=Release -DGAME=mvsc2
GAME=mvsc2 tools/translate.sh ROMS          # finds the game's code by running it, translates it, rebuilds
GAME=mvsc2 tools/explore.sh ROMS            # optional: more of the game's paths (training, versus, arcade)
GAME=mvsc2 tools/translate.sh ROMS 0
```

The same for `cvs2`, `ggxx`, `ggxxac`, `mbaa`, `ausfache`, `ikaruga`, `senko`, `undefeat`, `bdrdown`, `psyvar2`, `trizeal`, `sfz3u`, `pjustic`, `pstone2`, `cspike`, `doa2m`, `crzytaxi`, `zombrvn`, `vtennis2`, `fotns`, `dolphin`, `mslug6`, `kofxi`, `ggisuka`, `kofnw`, `ngbc`, `rumblef`, `rumblef2`, `samsptk`, `totd`, `hotd2`, `lupinsho` and `vf4`. A game with no translation still builds, and runs its code through the interpreter (slowly).

## The other systems

MARE's `tools/release/linux.sh` and `tools/release/windows.sh` build these games with the rest, from each one's translation in
`work/<id>/gen`.

## The checks

- `tools/check.sh ROMS`: translated code against the interpreter, frame by frame (GAME=cvs2 for the other game).
- `tools/check_rewrites.sh ROMS`: the hand-written routines against the game's code.
- `naomi-headless --game games/<id>/game.cfg --roms ROMS/<id>.zip --frames N --frame-hash`: one hash a frame, the
  same on every system.
- `naomi-headless ... --rollback-test N --frame-hash`: online play's rollback at its most: after every frame, back N
  frames and on again; the hashes must be a plain run's (`--no-draw` leaves the software renderer out, for speed).
- Online play between two headless copies: `naomi-headless ... --host PORT --net-service off --hash-log a.txt` and
  `naomi-headless ... --join 127.0.0.1:PORT --net-service off --hash-log b.txt`, each side's player's controls from
  `--press` and `--random` (`--net-fake LAG:JITTER:LOSS` for a bad network); the two logs must be the same.
  `GAME=mvsc2 ROMS=ROMS tools/check_online.sh` does it (`CODE=1`: joining by the code, through the service's loopback
  copy, the STUN servers and the router's forward as in a real match).
- `GAME=mvsc2 ROMS=ROMS tools/check_relay.sh`: matches through the relay (coturn's `turnserver` on this machine), each
  side with it beside the direct ways or with every packet through it (`--net-relay only`).
- `netplay_test`: the router's forward against routers made on this machine, the relay's TURN client, a strict network.
- `tools/audit.sh`: the repository's files (no game data, no keys, every file's license line).

How the toolkit works is in [TOOLKIT.md](TOOLKIT.md) and the other files here.
