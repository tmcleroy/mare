# Third-party notices

naomicomp is licensed under the GNU General Public License v3.0 (see `LICENSE`). Most of it was written for this
project. What follows is everything that was not, or that follows another project's work; the licenses of all of it
are compatible with the GPL-3.0.

## MAME (BSD-3-Clause parts)

`machine/mie.cpp` (the MIE's registers, the JVS host's framing and the 837-13551 I/O board's replies) follows MAME's
`src/mame/sega/mie.cpp`, `src/devices/machine/jvshost.cpp`, `jvsdev.cpp` and `src/mame/sega/jvs13551.cpp`;
`machine/naomi.cpp`'s maple bus and ROM board follow `maple-dc.cpp`, `naomig1.cpp` and `naomibd.cpp`;
`machine/aica.cpp`'s DMA follows `src/devices/sound/aica.cpp` (thanks to kingshriek);
`machine/des.h` is DES written from FIPS 46-3, by someone who had read `src/mame/sega/naomigd.cpp` (how the DIMM
board uses it);
`machine/aw_cart.h` (the Atomiswave's ROM board: its cipher's tables, registers and file-system addressing) follows
`src/mame/sega/awboard.cpp` (Olivier Galibert, Andreas Naive; after CaH4e3's notes), and `machine/aw_maple.h`'s
controller replies follow `src/mame/sega/dc-ctrl.cpp`;
`machine/m4_cart.h` (the M4 ROM board's cipher and its tables, where the PIC keeps the key, the ID register) follows
`src/mame/sega/naomim4.cpp` (Olivier Galibert, Andreas Naive);
`machine/m2_cart.h` and `machine/m2_tables.inc` (the M2 ROM board's 315-5881: its s-boxes, key schedules, stream
header and line decompressor, the board's RAM and registers) follow `src/mame/sega/315-5881_crypt.cpp` (Andreas Naive,
Olivier Galibert, David Haywood) and `naomim2.cpp` (Olivier Galibert);
`machine/chd.cpp` reads the CHD v5 format as `src/lib/util/chd.cpp` and `chdcodec.cpp` describe it. Those files
are under the BSD-3-Clause licence:

    Copyright (c) Olivier Galibert, ElSemi and the MAME team
    Copyright (c) ElSemi, Deunan Knute, R. Belmont (aica.cpp)
    Copyright (c) Olivier Galibert, Andreas Naive (awboard.cpp, naomim4.cpp)
    Copyright (c) Andreas Naive, Olivier Galibert, David Haywood (315-5881_crypt.cpp)
    Copyright (c) Olivier Galibert, Aaron Giles (naomigd.cpp, chd.cpp, chdcodec.cpp)

    Redistribution and use in source and binary forms, with or without modification, are permitted provided that the
    following conditions are met:

    1. Redistributions of source code must retain the above copyright notice, this list of conditions and the
       following disclaimer.
    2. Redistributions in binary form must reproduce the above copyright notice, this list of conditions and the
       following disclaimer in the documentation and/or other materials provided with the distribution.
    3. Neither the name of the copyright holder nor the names of its contributors may be used to endorse or promote
       products derived from this software without specific prior written permission.

    THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES,
    INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
    DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
    SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
    SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
    WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE
    USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

Other hardware facts (register addresses and bits) come from MAME's LGPL-2.1+ NAOMI and Dreamcast drivers and the
published SH-4 manuals; no code is taken from those.

## caique-rtl (MIT)

The sound (`third_party/caique_aica_model.cpp`, `third_party/caique_aica_model.h`, `third_party/caique_dsp_asm.h`,
`third_party/caique_dsp_float.h`: the
AICA's 64 voices, envelopes, filters, LFOs, effects DSP, timers and interrupt controllers) is the sample model of
[caique-rtl](https://github.com/skmp/caique-rtl) at 2d9898f, every rule of it measured on a Dreamcast, kept as it is
published but for the size of the RAM it plays from (`ram_size`, `use_ram`) and voices left out of the direct output
(`silenced` and `silencedEffects`, for a custom soundtrack), with the MIT licence at the end of each
file and in `licenses/caique-rtl-MIT.txt`:

    Copyright 2026 Stefanos Kornilios Mitsis Poiitidis

`tests/aica/` builds caique's test cases (not part of this repository) against naomicomp's AICA.

## skmp's Dreamcast measurements

How long the board's chips take and how its graphics chip works out a pixel (`machine/render_time.*`,
`machine/sh4_timing.*`, `machine/sh4_memory.*`, `video/board_raster.*`) follow what skmp and contributors found by testing
consoles, and published as [dreamcast-tests](https://github.com/skmp/dreamcast-tests), shrike4-rtl, polly2-rtl, polly2-docs
and polly2-rtl-data. Some of the rules were read in the source of refsw3, the reference renderer of
[nulldc3](https://github.com/skmp/nulldc3) (its `refcore`, BSD-3-Clause). Facts, measured numbers and the contents of the chip's tables are used; no code is. Their scenes and
console pictures are what the checks in `tests/` compare with, and are not part of this repository.

## cps2recomp

`machine/z80.*`, `runtime/state.h`, `port/png_write.h` and `tools/diorama/diorama.html` come from
[cps2recomp](https://github.com/tmcleroy/cps2recomp) (GPL-3.0-only, the same author).

## The decompilations of Marvel vs. Capcom 2 and Capcom vs. SNK 2 (names only)

gibletto's [mvc2-naomi-dc](https://github.com/gibletto/mvc2-naomi-dc) and [cvs2-naomi-dc](https://github.com/gibletto/cvs2-naomi-dc) (AGPL-3.0)
were read to learn what these games' routines and records are for. The names of some are given in comments and notes in `games/mvsc2/`,
`games/cvs2/` and `games/cvs2mf/`, and addresses of the Japanese Capcom vs. SNK 2 were found by them. None of their code is here;
`tools/symbols.sh` downloads their lists of names for whoever wants them.

## fdlibm

The twelve polynomial coefficients in `machine/fsca.h` (the SH-4's FSCA sine and cosine) are those of fdlibm's
`k_sin.c` and `k_cos.c`; the code around them is this project's. fdlibm's notice:

> Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved.
>
> Developed at SunPro, a Sun Microsystems, Inc. business.
> Permission to use, copy, modify, and distribute this software is freely granted, provided that this notice is
> preserved.

## dr_flac, dr_mp3, dr_wav and stb_vorbis

`third_party/dr_flac.h` (David Reid, https://github.com/mackron/dr_libs) decodes the FLAC hunks of CHD images and a
custom soundtrack's FLAC files; `third_party/dr_mp3.h` (dr_libs, after minimp3 by lieff) and `third_party/dr_wav.h`
(dr_libs) its MP3 and WAV files. Each is in the public domain or, at your choice, under MIT-0; both statements are at
the end of each file. `third_party/stb_vorbis.c` ([stb](https://github.com/nothings/stb) `stb_vorbis` 1.22, Sean
Barrett) decodes its Ogg Vorbis files; it is in the public domain or, at your choice, under MIT, both at the end of
the file.

## minih264 and minimp4 (CC0 1.0)

The video recording (`port/video_record.cpp`, the Capture tab's Record video) makes H.264 with minih264 and writes the
MP4 file with minimp4, both single files by Lieff, compiled by `port/encoders.c` and `port/encoders_mp4.c` (cps2recomp's
copies). Both are dedicated to the public domain (CC0 1.0); the statements are at the top of each file, and the
release archives carry them in `licenses/video-encoders.txt`. The sound is AAC from FAAC, downloaded at build time
(below).

| File | Project | Licence |
| --- | --- | --- |
| `third_party/minih264e.h` | [minih264](https://github.com/lieff/minih264) (commit 207dee3), with three changes marked in it: on macOS its byte order from `<machine/endian.h>`, ARM64's `vqtbl2_u8` for the `vtbl2q_u8` that does not exist, and a colour description in its sequence header (`H264E_VUI_BT709`: BT.709, limited range) | CC0 1.0 |
| `third_party/minimp4.h` | [minimp4](https://github.com/lieff/minimp4) (commit 65fab0a), unchanged | CC0 1.0 |

## wiiparty-recomp (GPL-3.0-or-later) and recomp-common (GPL-3.0)

`recomp-common/` is a copy of [recomp-common](https://github.com/tmcleroy/recomp-common) (the in-game menu, the
settings rules and the launcher; this author's, GPL-3.0), made by `tools/sync-common.sh` and never changed here. Its
launcher descends from the launcher of [wiiparty-recomp](https://github.com/arelkair/wiiparty-recomp) by arelkair
(GPL-3.0-or-later): `launcher/src/ui.cpp`, `ui.h` and `embedded.h` are that project's files nearly unchanged and are
marked GPL-3.0-or-later; `main.cpp`, parts of `app.cpp`, `game_process.cpp` and `embed_fonts.cmake` follow it.
recomp-common's own `THIRD_PARTY_NOTICES.md` has the table, file by file.

### LZMA SDK (public domain)

`recomp-common/lzma/` holds files of the LZMA SDK 26.06 by Igor Pavlov (https://www.7-zip.org/sdk.html), unchanged,
which `recomp-common/archive.cpp` uses to read a ROM set kept as a .7z. The LZMA SDK is in the public domain ("LZMA SDK
is written and placed in the public domain by Igor Pavlov"); recomp-common's `recomp-common/lzma/README.md` says which
files.

### Country flags (MIT)

`recomp-common/launcher/flags.png` (compiled into the launcher) holds every ISO country's flag from
[flag-icons](https://github.com/lipis/flag-icons) 7.2.3, Copyright (c) 2013 Panayiotis Lipiridis, MIT License;
`recomp-common/launcher/src/countries.h` has their names from it. A release carries the license as
`licenses/flag-icons-MIT.txt`.

## librashader and RetroArch's shaders

The Display page's Shader (port/shading.*, adapted from cps2recomp's) draws the picture through
[librashader](https://github.com/SnowflakePowered/librashader) 0.12.1, MPL-2.0 or GPL-3.0 (used here under GPL-3.0),
copyright (c) chyyran and its contributors. Its C header, `third_party/librashader.h`, is in this repository (MIT).
`librashader.dylib` in the macOS app (`.so` and `.dll` beside the programs on Linux and Windows) is built from its source (`tools/librashader.sh`) with the Rust crates its
`Cargo.lock` names; its licences are in the app's `Resources/licenses`.

The presets are RetroArch's [slang-shaders](https://github.com/libretro/slang-shaders) (commit `2b0530b`), with the
files they use, in the app's `Resources/shaders` (`shaders/` beside the programs elsewhere) (`tools/shaders.py`). Each file's licence is its own, stated at its
top: crt-geom-mini (after cgwg's crt-geom), CRT Royale (TroggleMonkey), CRT Guest (guest(r), Dr. Venom) and zfast-crt,
CRT Light (Greg Hogan) GPL-2.0-or-later; CRT Lottes (Timothy Lottes), scanline-fract (hunterk) and
sharp-bilinear-scanlines (rsn8887) public domain; CRT Newpixie (Mattias Gustavsson, adapted by hunterk) MIT or public
domain (the Unlicense), whichever one chooses; xBRZ (Hyllian, Zenju) and ScaleFX (Sp00kyFox) and the blur and gamma
includes MIT; the stock pass (libretro), ossc (DariusG), integer-scaling-scanlines and CRT Newpixie's frame picture
(`crtframe.png`, not drawn unless its Use Frame Image parameter is turned on) with no notice, and crt-geom-mini's
linearize pass none either.

The CRT DOS presets (`shaders/retro-crisis/`) are by Retro Crisis, from the
[GDV-NTSC pack](https://github.com/RetroCrisis/Retro-Crisis-GDV-NTSC) (2026.09.27), GPL-3.0, with their names and paths
changed. They draw with guest(r) and Dr. Venom's NTSC version of CRT Guest from slang-shaders, GPL-2.0-or-later, whose
three NTSC passes say only that they are based on Themaister's NTSC shader.

Cathode (`shaders/cathode/`) is the CRT of Jeffrey Wilbur's [nativeshvc](https://github.com/jeff-strutb/nativeshvc) 6.43.1 (commit
`4bd8899`), made into a slang preset (`cathode.slangp` says what changed). **AGPL-3.0**, copyright (C) 2026 Jeffrey Wilbur; its
license and notice are beside it (`LICENSE`, `NOTICE`) and go with every build. It is shader files read as the game runs, not
compiled into any program; the GPL-3.0's section 13 allows the two together.

## Downloaded at build time

None of these is stored in this repository.

| Component | License | Used for |
| --- | --- | --- |
| [SDL 3](https://libsdl.org) | zlib. Copyright (C) 1997-2026 Sam Lantinga | Window, input, audio, GPU (games and launcher) |
| [Dear ImGui](https://github.com/ocornut/imgui) | MIT. Copyright (c) 2014-2026 Omar Cornut | The launcher's interface, compiled into the launcher |
| [Inter](https://rsms.me/inter/) | SIL Open Font License 1.1. Copyright (c) 2016 The Inter Project Authors | One of the launcher's two fonts, compiled into the launcher |
| [Inter](https://rsms.me/inter/) SemiBold, [Jersey 10](https://github.com/scfried/soft-type-jersey), [stb_truetype](https://github.com/nothings/stb) | SIL Open Font License 1.1 (Inter: copyright 2020 The Inter Project Authors; Jersey 10: copyright 2023 The Soft Type Project Authors); stb_truetype public domain, or MIT | The Overlay font's and the menu's letters, compiled into the games from MARE's `third_party/` (`../THIRD_PARTY_NOTICES.md`) |
| [zlib](https://zlib.net), [liblzma](https://tukaani.org/xz/) | zlib; 0BSD / public domain | Reading sets' zips and CHD images; the system's |
| [FAAC](https://github.com/knik0/faac) 2.2 | LGPL-2.1-or-later. Copyright (C) 2001 Menno Bakker, (C) 2002-2017 Krzysztof Nikiel, and its other authors (its `AUTHORS`) | The video recording's sound (AAC), compiled into every game's program from its release's sources (its `libfaac/`, but for the SSE2 quantizer) with `port/faac_config.h`; a release carries its licence as `licenses/FAAC-LGPL-2.1.txt` |
| [Zstandard](https://github.com/facebook/zstd) 1.5.7 | BSD-3-Clause. Copyright (c) Meta Platforms, Inc. and affiliates | Reading CHD images compressed with Zstandard (a Dreamcast disc's, newer GD-ROMs'): its decompressor's C sources (`lib/common/`, `lib/decompress/`), from its release's archive checked against its SHA-256, compiled into every program; Linux and Windows releases carry its licence as `licenses/zstd-BSD-3-Clause.txt` |
| [Switchres](https://github.com/antonioginer/switchres) 2.2.2 | GPL-2.0-or-later (used here under GPL-3.0). Copyright 2010-2021 Chris Kennedy, Antonio Giner, Alexandre Wodarczyk, Gil Delescluse | The Windows games' Arcade monitor modes made at the board's exact rate (`recomp-common/arcade_screen.h`, `recomp-common/switchres.cmake`): its common and Windows sources, as published, compiled into the program |

## What is not included

Nothing from any game or board is in this repository: no ROM, GD-ROM image or part of one, no BIOS, no graphics,
sound or text, no key, and nothing made from a game's programs. The games' folders (`games/<id>/`) hold this
project's own code and notes about each game (addresses and record layouts found by the author, the set's file names
and checksums), and the pictures in `docs/screenshots/` are made by the programs from the author's own sets.
Code translated from a game is made on the machine of someone who has the game, and is never part of this
repository. A GD-ROM game's key is read from the player's own security PIC when the game loads.

`machine/aica_driver*.cpp` do in C++ what the games' own sound driver program (Sega's, for the board's ARM sound CPU)
does, written from watching and disassembling it; no part of that program is in them.

### Korean fonts

The launcher and the games use [Gowun Dodum](https://github.com/yangheeryu/Gowun-Dodum), copyright 2021 The Gowun Dodum Project Authors.
The in-game menu's code also holds the Hangul syllables from [Galmuri7](https://github.com/quiple/galmuri), copyright 2019–2025 Lee Minseo.
Both fonts use the SIL Open Font License 1.1. See `recomp-common/launcher/GowunDodum-OFL.txt` and `recomp-common/Galmuri-OFL.txt`.
