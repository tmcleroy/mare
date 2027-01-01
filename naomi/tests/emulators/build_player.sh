#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# player.bin with Debian's SH-4 compiler, in a container: build_player.sh OUT_FOLDER
set -e
cd "$(dirname "$0")"
OUT=$(cd "${1:?usage: build_player.sh OUT_FOLDER}" && pwd)
printf 'FROM debian:bookworm-slim\nRUN apt-get update -qq && apt-get install -y -qq --no-install-recommends gcc-sh4-linux-gnu binutils-sh4-linux-gnu >/dev/null\n' |
    docker build -q --platform linux/amd64 -t naomi-sh4 - >/dev/null
docker run --rm --platform linux/amd64 -v "$PWD":/s:ro -v "$OUT":/o -w /s naomi-sh4 sh -c 'sh4-linux-gnu-gcc -ml -O1 -fno-ipa-ra -ffreestanding -fno-builtin -nostdlib -fno-pic -fno-pie -no-pie -static -Wl,--build-id=none -T player.ld start.S player.c -o /o/player.elf && sh4-linux-gnu-objcopy -O binary /o/player.elf /o/player.bin && sh4-linux-gnu-gcc -ml -O1 -fno-ipa-ra -ffreestanding -fno-builtin -nostdlib -fno-pic -fno-pie -no-pie -static -Wl,--build-id=none -T player.ld start.S loops.c -o /o/loops.elf'
