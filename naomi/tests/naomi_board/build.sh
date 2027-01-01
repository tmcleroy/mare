#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# build.sh OUT_FOLDER: naomi_board_test.bin (the image to netboot) and board_test.elf, with Debian trixie's SH-4 compiler
# (GCC 14) in a container. Not bookworm's GCC 12 (tests/emulators' naomi-sh4): its SH-4 code drops the test of a value
# read just after a call and branches on what the call left in T, so results showed as the wrong words (a 4-line case:
# void f(void) { g(); h(*p ? "A" : "B"); })
set -e
cd "$(dirname "$0")"
OUT=$(cd "${1:?usage: build.sh OUT_FOLDER}" && pwd)
printf 'FROM debian:trixie-slim\nRUN apt-get update -qq && apt-get install -y -qq --no-install-recommends gcc-sh4-linux-gnu binutils-sh4-linux-gnu >/dev/null\n' |
    docker build -q --platform linux/amd64 -t naomi-sh4-gcc14 - >/dev/null
docker run --rm --platform linux/amd64 -v "$PWD":/s:ro -v "$OUT":/o -w /s naomi-sh4-gcc14 sh -c 'sh4-linux-gnu-gcc -ml -O1 -fno-ipa-ra -ffreestanding -fno-builtin -nostdlib -fno-pic -fno-pie -no-pie -static -Wall -Wl,--build-id=none -Wl,-z,noexecstack -T board_test.ld start.S board_test.c -lgcc -o /o/board_test.elf && sh4-linux-gnu-objcopy -O binary /o/board_test.elf /o/board_test.bin'
python3 make_rom.py "$OUT/board_test.bin" "$OUT/naomi_board_test.bin"
# For naomicomp: the image as a ROM set (nbt.zip) and its game.cfg, the board a plain ROM cartridge
rm -f "$OUT/nbt.zip"
(cd "$OUT" && cp naomi_board_test.bin nbt.bin && zip -q nbt.zip nbt.bin && rm nbt.bin)
CRC=$(python3 -c 'import sys, zlib; print("%08x" % zlib.crc32(open(sys.argv[1], "rb").read()))' "$OUT/naomi_board_test.bin")
printf 'name = NAOMI board test\ntitle = NAOMI board test\nid = nbt\nrom_set = nbt\nrom_size = 0x200000\nrom = nbt.bin:%s@0x0\n' "$CRC" >"$OUT/nbt.cfg"
echo "$OUT/naomi_board_test.bin"
