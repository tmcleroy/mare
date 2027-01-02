# Building MARE from source

You need your own ROM sets ([SETS.md](SETS.md)). Each game's code is translated to C++ from your set on your own machine, into `work/`;
neither that nor what is built from it is in this repository.

Tools: CMake, Ninja, a C++20 compiler (Apple clang or GCC 13 or later), Python 3.11 or later, SDL 3, zlib and liblzma. On a Mac:
`brew install cmake ninja sdl3 xz`. The first build downloads a few libraries ([THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md)).

## A Sony ZN, G-Net, Namco or ST-V game

```sh
make explore GAME=sfex2p ROMS=../zn-roms    # plays it, finds its code, translates it; an ST-V game: STV_ROMS=
make GAME=sfex2p                            # build/sfex2p
build/sfex2p --roms ../zn-roms/sfex2p.zip
```

Exploring takes a long time, once for each game. A game built without it runs in an interpreter, slowly.
[RECOMPILER.md](RECOMPILER.md) says how it works. Virtua Fighter 2 is the same with `MODEL2_ROMS=`: [MODEL2.md](MODEL2.md);
Heavy Unit with `KANEKO_ROMS=`: [KANEKO.md](KANEKO.md).

## A NAOMI or Atomiswave game

```sh
cd naomi
make GAME=ikaruga
GAME=ikaruga tools/translate.sh ../../naomi-roms
build/ikaruga/ikaruga --roms ../../naomi-roms
```

[naomi/docs/BUILDING.md](../naomi/docs/BUILDING.md) has the rest.

## The launcher, and the whole app

`make launcher` builds `build/mare-launcher`. `make app` makes the Mac app of every game that is translated.
[UPDATES.md](UPDATES.md#making-one) has the packages for the other systems.

## Without a ROM set

`make check`, here and in `naomi/`, runs every check that needs no game.
