# Third-party notices

MARE is GPL-3.0-only (`LICENSE`). The licence texts of the parts below that ask to travel with the programs are in `licenses/`, in
the repository and in every download. The NAOMI and Atomiswave games' own notices are `naomi/THIRD_PARTY_NOTICES.md`
(`THIRD_PARTY_NOTICES-naomi.md` in a download).

## MAME (BSD-3-Clause)

Sony's ZN boards (`boards/zn/`, with Capcom's half in `boards/zn/capcom.h` and `capcom.cpp`) and the CAT702 (`chips/cat702.h`) were written with MAME's drivers as the reference:
`src/mame/sony/zn.cpp` (smf, R. Belmont), `znmcu.cpp` and `cat702.cpp` (smf), `src/devices/cpu/psx/` (`psx.cpp`, `sio.cpp`,
`dma.cpp`, `rcnt.cpp`, `irq.cpp`, `gte.cpp`; smf), `src/devices/video/psx.cpp` (smf) and `src/devices/sound/spu.cpp`
(pSXAuthor, R. Belmont). The memory map, the serial port's behaviour, the microcontroller's answers (its program was never
dumped: `boards/zn/znmcu.h`), the CAT702's transform and the later GPU's 1024-line addresses (`boards/zn/gpu.h`,
`boards/zn/gpu.cpp`) are as MAME has them.

The QSound chip (`chips/qsound.*`, by way of cps2recomp) follows `src/devices/sound/qsoundhle.cpp` (superctr, Valley Bell):
what the chip's program does with its registers, the voices, the echo, the start-up states and the output filters, whose tables
are read from the player's own copy of the chip's ROM. The pan curve used without that ROM is not its.

Eighting/Raizing's half (`boards/zn/raizing.h`, `raizing.cpp`) and Taito's (`boards/zn/taito.h`, `taito.cpp`) are after `zn.cpp`
and `src/mame/taito/taito_zm.cpp` (Olivier Galibert, hap, superctr, cam900). The YMF271 (`chips/ymf271.h`, `chips/ymf271.cpp`,
by way of spelunkomp) follows `src/devices/sound/ymf271.cpp` (R. Belmont, Olivier Galibert, hap, superctr).

Taito's older board (FX-1A: `boards/zn/taito_fx1a.h`, `taito_fx1a.cpp`) is after `zn.cpp` too, with its TC0140SYT after
`src/mame/taito/taitosnd.cpp` (Philip Bennett); its YM2610B is ymfm's (below).

Taito's G-Net (`boards/zn/gnet.h`, `gnet.cpp`) is after `src/mame/sony/taitogn.cpp` (Olivier Galibert, smf), `src/devices/machine/rf5c296.cpp` (smf),
`ataflash.cpp`, `atastorage.cpp` (smf) and `intelfsh.cpp` (Aaron Giles). The card images (`runtime/chd.*`) are read as
`src/lib/util/chd.cpp`, `chdcodec.cpp` and `huffman.cpp` (Aaron Giles) lay them out.

Kaneko's board of three Z80s (`boards/kaneko/`) was written with `src/mame/kaneko/hvyunit.cpp` (Angelo Salese, Tomasz Slanina, David Haywood;
LGPL-2.1+) and `kan_pand.cpp` (David Haywood, Luca Elia) read for how it is wired and what its sprite chip does; none of their code is here. Its 8751
(`cpus/mcs51/`) was written with `src/devices/cpu/mcs51/` (Steve Ellenoff, Manuel Abadia, Couriersud) beside it. Two of the board's times were also looked up
in the FPGA core [rm-KanekoPandora](https://github.com/rmonic79/rm-KanekoPandora_MiSTer) (GPL-3.0-or-later), of which nothing is here either.

Namco's System 12 (`boards/zn/namco12.h`, `namco12.cpp`) is after `src/mame/namco/namcos12.cpp` (smf, R. Belmont and others), with
its clock after `src/devices/machine/rtc4543.cpp` (R. Belmont); the H8/3002 (`cpus/h8/h83002.h`, `h83002.cpp`) was written with
`src/devices/cpu/h8/` (Olivier Galibert) beside it, and the C352 (`chips/c352.*`) follows `src/devices/sound/c352.cpp` (R. Belmont,
superctr).

Namco's System 11 (`boards/zn/namco11.h`, `namco11.cpp`) is after `src/mame/namco/namcos11.cpp` and `ns11prot.cpp` (smf, R. Belmont),
and the older graphics chip's commands after `src/devices/video/psx.cpp` (smf); the M37702 (`cpus/m37702/m37702.h`, `m37702.cpp`) was written from
Mitsubishi's manuals with `src/devices/cpu/m37710/` (R. Belmont, Karl Stenrud) beside it.

Sega's Model 2 (`boards/model2/machine.h`, `machine.cpp`, `boards/model2/video.h`, `boards/model2/geometry.cpp`, `boards/model2/raster.cpp`) is after `src/mame/sega/model2.cpp`, `model2_v.cpp` and `model2rd.ipp` (R. Belmont, Olivier Galibert,
ElSemi, Angelo Salese, Matthew Daniels), `segaic24.cpp` (Olivier Galibert) and `315_5649.cpp` (Dirk Best). Its processors are after
`src/devices/cpu/i960/` (`cpus/i960/i960.h`, `cpus/i960/i960.cpp`, `one.h`; Farfetch'd, R. Belmont) and `src/devices/cpu/mb86233/` (`cpus/mb86233/mb86233.h`, `cpus/mb86233/mb86233.cpp`, `one.h`; Olivier Galibert).
Formulas and tables in these are MAME's, under the licence below. Where Intel's manual says otherwise than MAME's i960 was learnt
from the audit in the Model 2 core for MiSTer (sega-model2-mister, `docs/i960-intel-audit.md`, GPL-3.0-or-later): facts, no code.

These files are MAME's own code, changed to stand alone, and stay under the BSD-3-Clause licence below:

- `cpus/mn10200/mn10200.h`, `cpus/mn10200/ops.h`, `cpus/mn10200/mn10200.cpp`: `src/devices/cpu/mn10200/` (Olivier Galibert, R. Belmont, hap)
- `chips/zsg2.h`, `chips/zsg2.cpp`: `src/devices/sound/zsg2.cpp` (Olivier Galibert, R. Belmont, hap, superctr)
- `chips/tms57002.h`, `chips/tms57002.cpp`, `chips/tms57002_ops.h`: `src/devices/cpu/tms57002/` (Olivier Galibert)

    Copyright (c) the MAME contributors named above (each file's copyright-holders).

    Redistribution and use in source and binary forms, with or without modification, are permitted provided that the
    following conditions are met:

    1. Redistributions of source code must retain the above copyright notice, this list of conditions and the following
       disclaimer.
    2. Redistributions in binary form must reproduce the above copyright notice, this list of conditions and the following
       disclaimer in the documentation and/or other materials provided with the distribution.
    3. Neither the name of the copyright holder nor the names of its contributors may be used to endorse or promote
       products derived from this software without specific prior written permission.

    THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES,
    INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
    DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
    SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
    SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
    WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
    OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

## ymfm (BSD-3-Clause)

`ymfm.*`, `ymfm_adpcm.*`, `ymfm_fm.*`, `ymfm_opn.*` and `ymfm_ssg.*` in `third_party/` are the part of Aaron Giles' ymfm (github.com/aaronsgiles/ymfm) that makes the YM2610 family.
Copyright (c) 2021, Aaron Giles. All rights reserved. Its licence is the one just above, and at the top of each file.
MARE added one function to `ymfm_opn.*`: `ym2203::fm_of`.

## psx-spx

The PlayStation's CPU, GTE, GPU, sound unit, DMA and timers were written from the psx-spx documentation (Martin Korth's
no$psx specifications and the community's corrections). The sound unit's interpolation table (`boards/zn/spu_gauss.h`)
is the chip's, as published there.

## satrecomp (GPL-3.0-only, the same author) and Ymir (GPL-3.0)

Sega's ST-V (`boards/stv/`, `cpus/sh2/`) is [satrecomp](https://github.com/tmcleroy/satrecomp)'s Saturn, changed for the board. satrecomp's
models of the Saturn's chips were written with [Ymir](https://github.com/StrikerX3/Ymir), a Sega Saturn emulator by StrikerX3 and
contributors, open beside them, and checked against its state. None of Ymir is compiled or linked in, but register layouts, timing tables
and instruction timings were read from it, and many names, and in places a line or an expression, are the same as its. The VDP1's counting
rules (`boards/stv/video_counters.h`) were learnt from its `vdp1_steppers.hpp`. Where the law would call any of that derived from
Ymir, it is used under the GPL-3.0, and this is its notice.

## spelunkomp and cps2recomp (GPL-3.0-only, the same author)

`frontend/` and `runtime/` began as spelunkomp's `port/` and `runtime/`, which came in part from
cps2recomp. `cpus/z80/` and `chips/qsound.*` are cps2recomp's `sound/`. `cpus/m68k/` and
`chips/ymf271.*` are spelunkomp's, the first of them cps2recomp's before that.

## librashader and RetroArch's shaders

`third_party/librashader.h` is [librashader](https://github.com/SnowflakePowered/librashader)'s C loader header (MIT), kept as its project
publishes it. A download has the library itself beside the programs (`librashader.dylib`, `librashader.so`), 0.12.1, MPL-2.0 or GPL-3.0, used
here under the GPL-3.0, copyright (c) chyyran and its contributors. One condition in it is changed
(`naomi/tools/librashader.sh` makes the change as it unpacks the source, and says why). The presets in `shaders/` are from RetroArch's
[slang-shaders](https://github.com/libretro/slang-shaders); each file has its own licence at its top, and `THIRD_PARTY_NOTICES-naomi.md`
lists them. One line of CRT Royale's is changed (`naomi/tools/shaders.py`, which says why).

Cathode (`naomi/shaders/cathode/`) is the CRT of Jeffrey Wilbur's [nativeshvc](https://github.com/jeff-strutb/nativeshvc) 6.43.1 (commit
`4bd8899`), made into a slang preset (`cathode.slangp` says what changed). **AGPL-3.0**, copyright (C) 2026 Jeffrey Wilbur; its
license and notice are beside it (`LICENSE`, `NOTICE`) and go with every build. It is shader files read as the game runs, not
compiled into any program; the GPL-3.0's section 13 allows the two together.

## dr_flac (public domain, or MIT No Attribution)

`third_party/dr_flac.h` is David Reid's FLAC decoder, unchanged: card images hold some of their blocks as FLAC. Its terms are at its end.

## MARE's fonts: stb_truetype, Inter, Jersey 10, Gowun Dodum

`third_party/stb_truetype.h` is Sean Barrett's font rasteriser ([stb](https://github.com/nothings/stb) `stb_truetype`
1.28), unchanged: public domain, or MIT (its terms are at its end); frontend/overlay_font.cpp draws the letters over the
game and the in-game menu's with it. `third_party/inter_semibold.inc` is [Inter](https://rsms.me/inter/) SemiBold, its Latin letters alone,
copyright 2020 The Inter Project Authors, and `third_party/jersey10.inc` is
[Jersey 10](https://github.com/scfried/soft-type-jersey), its Latin letters alone, copyright 2023 The Soft Type Project
Authors: both under the SIL Open Font License 1.1 (licenses/Inter-OFL-1.1.txt, licenses/Jersey10-OFL-1.1.txt), made with
fontTools as their first lines say; taken from cps2recomp. The launcher's letters are the same two: Jersey 10 from that file, and Inter
Medium, Bold and Black Italic from Inter's own release, which the build fetches. `third_party/gowun_dodum_ks.inc` is
[Gowun Dodum](https://github.com/yangheeryu/Gowun-Dodum), its 2,350 Korean syllables of KS X 1001 alone, copyright 2021 The Gowun Dodum
Project Authors, under the same license (licenses/GowunDodum-OFL-1.1.txt): the Korean of the games' menu and of the text over the game.

## recomp-common (GPL-3.0-only, the same author)

`recomp-common/` is a copy (`tools/sync-common.sh`) of [recomp-common](https://github.com/tmcleroy/recomp-common), whose own notices have each
file. In a download of MARE, of others':

- **wiiparty-recomp** by arelkair (GPL-3.0-or-later): `launcher/src/ui.cpp`, `ui.h`, `embedded.h` and parts of the launcher after them.
- **LZMA SDK** by Igor Pavlov (public domain): the 7z reader. **libarchive** (BSD): the rar reader.
- **flag-icons** by Panayiotis Lipiridis (MIT): the countries' flags. **Galmuri** and **Gowun Dodum** (SIL Open Font License 1.1): Korean letters.

## Fetched by the build and compiled in

| | Licence | For |
|---|---|---|
| [SDL 3](https://libsdl.org) | zlib. Copyright (C) 1997-2026 Sam Lantinga | windows, sound, controllers, the GPU |
| [Dear ImGui](https://github.com/ocornut/imgui) | MIT. Copyright (c) 2014-2026 Omar Cornut | the launcher's window |
| [Inter](https://rsms.me/inter/) | SIL Open Font License 1.1. Copyright (c) 2016 The Inter Project Authors | letters in the launcher |
| [stb](https://github.com/nothings/stb) | public domain, or MIT. Sean Barrett | pictures in the launcher |
| [FAAC](https://github.com/knik0/faac) 2.2 | LGPL-2.1-or-later | sound in recorded videos, in the NAOMI and Atomiswave games |
| minih264, minimp4 | CC0 1.0 | recorded videos, in the same |

## 315-5881 decryption (chips/sega_5881.h, chips/sega_5881_tables.inc)

After MAME's 315-5881 device, by Andreas Naive, Olivier Galibert and David Haywood. BSD-3-Clause:

Redistribution and use in source and binary forms, with or without modification, are permitted provided that the
following conditions are met:

1. Redistributions of source code must retain the above copyright notice, this list of conditions and the following
   disclaimer.
2. Redistributions in binary form must reproduce the above copyright notice, this list of conditions and the following
   disclaimer in the documentation and/or other materials provided with the distribution.
3. Neither the name of the copyright holder nor the names of its contributors may be used to endorse or promote products
   derived from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES,
INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

## Lucide (ISC, and MIT for Feather's)

The launcher's icons (assets/icons/lucide/, launcher/src/icon_paths.inc), from https://lucide.dev.

```
ISC License

Copyright (c) 2026 Lucide Icons and Contributors

Permission to use, copy, modify, and/or distribute this software for any
purpose with or without fee is hereby granted, provided that the above
copyright notice and this permission notice appear in all copies.

THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.

---

The following Lucide icons are derived from the Feather project:

airplay, alert-circle, alert-octagon, alert-triangle, aperture, arrow-down-circle, arrow-down-left, arrow-down-right, arrow-down, arrow-left-circle, arrow-left, arrow-right-circle, arrow-right, arrow-up-circle, arrow-up-left, arrow-up-right, arrow-up, at-sign, calendar, cast, check, chevron-down, chevron-left, chevron-right, chevron-up, chevrons-down, chevrons-left, chevrons-right, chevrons-up, circle, clipboard, clock, code, columns, command, compass, corner-down-left, corner-down-right, corner-left-down, corner-left-up, corner-right-down, corner-right-up, corner-up-left, corner-up-right, crosshair, database, divide-circle, divide-square, dollar-sign, download, external-link, feather, frown, hash, headphones, help-circle, info, italic, key, layout, life-buoy, link-2, link, loader, lock, log-in, log-out, maximize, meh, minimize, minimize-2, minus-circle, minus-square, minus, monitor, moon, more-horizontal, more-vertical, move, music, navigation-2, navigation, octagon, pause-circle, percent, plus-circle, plus-square, plus, power, radio, rss, search, server, share, shopping-bag, sidebar, smartphone, smile, square, table-2, tablet, target, terminal, trash-2, trash, triangle, tv, type, upload, x-circle, x-octagon, x-square, x, zoom-in, zoom-out

The MIT License (MIT) (for the icons listed above)

Copyright (c) 2013-present Cole Bemis

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## SDL 3 (zlib licence), changed in the Windows build

SDL 3, Copyright (C) 1997-2026 Sam Lantinga, https://libsdl.org. The Windows build's SDL3.dll is an altered version, not the
original: the shaders SDL has of its own for Direct3D 12 are compiled as shader model 5.1 (DXBC), not 6.0 (DXIL), which
AMD's driver of 2018 crashes on. `tools/release/patch_sdl.py` makes the change as the build unpacks SDL's source, and
`tools/release/sdl/` holds its shaders, SDL's own but for that. The licence is in `licenses/SDL3-zlib.txt` of the download.

## MARE's launcher window and the NAOMI games in it

- **Zstandard** 1.5.7's decoder, fetched by the build: reading a NAOMI disc image. Copyright (c) Meta Platforms, Inc. and
  affiliates. BSD 3-clause.
- **XZ Utils' liblzma**, of the machine that builds: the same. 0BSD (older versions: public domain).
- The NAOMI and Atomiswave games' own notices: `naomi/THIRD_PARTY_NOTICES.md`.
